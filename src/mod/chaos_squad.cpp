#include "mod/chaos_squad.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"

#include <array>
#include <string>
#include <cstdint>

namespace so {
namespace {

// --- Direcciones (RVA) en Sunset.exe -----------------------------------------
// ModeLobby_StartGame(ModeLobby* lobby, int gameType, bool showPrompt).
constexpr uintptr_t kStartGameRva = 0x2BB560;
// Sus primeros 14 bytes, que copiamos al trampolín (ninguno es relativo).
constexpr std::array<uint8_t, 14> kStartGameExpected{
    0x48, 0x89, 0x74, 0x24, 0x18,  // mov [rsp+0x18], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x30,        // sub rsp, 0x30
    0x83, 0x79, 0x14, 0x07,        // cmp dword [rcx+0x14], 7
};
// WorldList_GetWorld(lista, índice, tipo): el mundo nº `índice` del tipo dado.
constexpr uintptr_t kGetWorldRva = 0x12AB610;
constexpr uintptr_t kWorldListRva = 0x353A0E8;  // La lista global de mundos.
// GetGameType(): el tipo de partida actual (0 campaña, 1 Chaos Squad).
constexpr uintptr_t kGetGameTypeRva = 0x12AA140;

// GameManagerRiotSquad_Update(manager, dt): el "director" de Chaos Squad. Es
// una máquina de estados: el estado actual es un byte en manager+0x88 (0 a 29).
constexpr uintptr_t kRiotUpdateRva = 0x560070;
constexpr std::array<uint8_t, 18> kRiotUpdateExpected{
    0x40, 0x55,                                // push rbp
    0x53,                                      // push rbx
    0x48, 0x8D, 0xAC, 0x24, 0x68, 0xFE, 0xFF, 0xFF,  // lea rbp, [rsp-0x198]
    0x48, 0x81, 0xEC, 0x98, 0x02, 0x00, 0x00,  // sub rsp, 0x298
};
constexpr size_t kRiotStateOffset = 0x88;
// En el paso 2 el director busca la "zona" de la ciudad donde jugar. En Xbox
// la elegía la cabina (o el emparejamiento); en PC nadie la elige y el
// director espera para siempre. La guardamos nosotros.
constexpr int kRiotStateChooseArea = 2;
constexpr size_t kRiotConfigOffset = 0x90;      // manager+0x90: GameManagerRiotSquadConfig*
constexpr size_t kRiotAreaHashOffset = 0xFC;    // manager+0xFC: zona elegida (hash del nombre; 0 = ninguna)
constexpr size_t kConfigAreasOffset = 0x228;    // config+0x228: lista de zonas (RiotSquadAreaDef)
constexpr size_t kConfigAreaCountOffset = 0x230;  // config+0x230: cuántas zonas hay
constexpr size_t kAreaDefSize = 0x78;
constexpr size_t kAreaNameOffset = 0x08;        // RiotSquadAreaDef+0x08: nombre (char*)
constexpr size_t kAreaMissionsOffset = 0x20;    // RiotSquadAreaDef+0x20: misiones (RiotSquadMissionDef)
constexpr size_t kAreaMissionCountOffset = 0x28;
constexpr size_t kMissionDefSize = 0x160;
constexpr size_t kMissionNameOffset = 0x08;     // Suponemos que el nombre va igual que en la zona.
constexpr size_t kMissionHashOffset = 0x104;    // Hash con el que el director busca la misión.
// RiotSquadMissionType: 0 = kFirst (primera de la ronda), 1 = kMiddle (al azar),
// 2 = kLast (Night Defense). En el paso 2 el director busca una kFirst que no
// tenga activado el byte +0x148; si no hay, salta directo a la defensa nocturna.
constexpr size_t kMissionTypeOffset = 0x118;
constexpr size_t kMissionBlockedOffset = 0x148;
constexpr uint32_t kMissionTypeFirst = 0;
constexpr uint32_t kMissionTypeMiddle = 1;
constexpr size_t kMissionScriptOffset = 0xF8;     // RiotSquadMissionDef+0xF8: nombre del guion de la misión (char*)
// manager+0x100: hash de la misión en curso. Al terminar una misión, el
// director solo avanza si el aviso trae este mismo hash.
constexpr size_t kRiotMissionHashOffset = 0x100;
// Gestor de misiones del juego (puntero global) y su consulta de estado.
constexpr uintptr_t kMissionManagerPtrRva = 0x41FB948;
constexpr uintptr_t kMissionStatusRva = 0x1241170;
// HashString(texto, semilla): el mismo hash que usa el juego para comparar nombres.
constexpr uintptr_t kHashStringRva = 0x1E42290;
constexpr uint32_t kHashSeed = 0xEDB88320;
// Objeto global del estado del mundo (lo usa el paso 3 del director).
constexpr uintptr_t kGetWorldStateRva = 0x125EB90;
// La actualización solo avanza si estas dos comprobaciones dan "sí".
constexpr size_t kIsAuthorityVtableSlot = 0x30 / 8;  // manager->vtable[6]()
constexpr uintptr_t kRiotReadyRva = 0x55DC40;        // RiotSquad_IsReady()

constexpr int kGameTypeCampaign = 0;
constexpr int kGameTypeChaosSquad = 1;

using StartGameFn = void (*)(void* lobby, int gameType, bool showPrompt);
using GetWorldFn = void* (*)(void* worldList, int index, int gameType);
using GetGameTypeFn = int (*)();

using RiotUpdateFn = void (*)(void* manager, float dt);
using BoolMethodFn = bool (*)(void* self);
using BoolFn = bool (*)();
using MissionStatusFn = int (*)(void* missionManager, const char* script);
using GetWorldStateFn = void* (*)();
using HashStringFn = uint32_t (*)(const char* text, uint32_t seed);

uintptr_t g_exeBase = 0;
RiotUpdateFn g_originalRiotUpdate = nullptr;
bool g_enabled = false;
int g_areaIndex = 0;
void* g_preparedFor = nullptr;  // Director al que ya preparamos la ronda (en este paso 2).
uint32_t g_nextMission = 0;
uint8_t* g_currentMission = nullptr;  // RiotSquadMissionDef que elegimos en esta ronda.      // Siguiente misión a elegir (vamos en orden).
StartGameFn g_originalStartGame = nullptr;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

const char* GameTypeName(int type) {
  switch (type) {
    case kGameTypeCampaign:
      return "campaña";
    case kGameTypeChaosSquad:
      return "Chaos Squad";
    default:
      return "desconocido";
  }
}

// El juego llama aquí (en su propio hilo) cuando va a empezar una partida.
void StartGameDetour(void* lobby, int gameType, bool showPrompt) {
  log::Info("[Chaos] El juego va a empezar una partida de tipo {} ({})", gameType, GameTypeName(gameType));
  if (g_enabled && gameType == kGameTypeCampaign) {
    void* worldList = reinterpret_cast<void*>(g_exeBase + kWorldListRva);
    void* world = GameFunction<GetWorldFn>(kGetWorldRva)(worldList, 0, kGameTypeChaosSquad);
    if (world) {
      log::Info("[Chaos] Hay mundo de Chaos Squad (0x{:X}); cambio la partida a Chaos Squad",
                reinterpret_cast<uintptr_t>(world));
      gameType = kGameTypeChaosSquad;
    } else {
      log::Warn("[Chaos] El juego no tiene ningún mundo de Chaos Squad cargado; sigo con la campaña");
    }
  }
  g_originalStartGame(lobby, gameType, showPrompt);
  log::Info("[Chaos] Tipo de partida tras empezar: {}", GameFunction<GetGameTypeFn>(kGetGameTypeRva)());
}

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

// Lo que vimos en la última vuelta, para escribir en el log solo los cambios.
struct RiotSnapshot {
  void* manager = nullptr;
  int state = -1;
  bool authority = false;
  bool ready = false;
  uint32_t spawnTarget = 0;    // manager+0xA8: punto al que llevar al equipo (0 = ninguno)
  uint8_t teleportDone = 0;    // manager+0xAD: 1 = ya copió la posición de ese punto
  uint32_t worldBusyA = 0;     // mundo+0x18090 y mundo+0x182B8: el paso 3 espera a que
  uint32_t worldBusyB = 0;     // los dos sean 0 (¿cargando / pantalla en negro?)
  bool operator==(const RiotSnapshot&) const = default;
};
RiotSnapshot g_lastRiot;

RiotSnapshot TakeSnapshot(void* manager) {
  RiotSnapshot now;
  now.manager = manager;
  now.state = *reinterpret_cast<int8_t*>(static_cast<uint8_t*>(manager) + kRiotStateOffset);
  auto** vtable = *reinterpret_cast<void***>(manager);
  now.authority = reinterpret_cast<BoolMethodFn>(vtable[kIsAuthorityVtableSlot])(manager);
  now.ready = GameFunction<BoolFn>(kRiotReadyRva)();
  now.spawnTarget = Field<uint32_t>(manager, 0xA8);
  now.teleportDone = Field<uint8_t>(manager, 0xAD);
  if (void* world = GameFunction<GetWorldStateFn>(kGetWorldStateRva)()) {
    now.worldBusyA = Field<uint32_t>(world, 0x18090);
    now.worldBusyB = Field<uint32_t>(world, 0x182B8);
  }
  return now;
}

// Lee un nombre del juego (char*) sin arriesgarnos a leer memoria inválida.
std::string ReadName(const void* text) {
  char buffer[64] = {};
  if (!text || !memory::SafeCopy(reinterpret_cast<uintptr_t>(text), buffer, sizeof(buffer) - 1)) {
    return "(sin nombre)";
  }
  std::string name(buffer);
  for (char c : name) {
    if (c < 0x20 || c > 0x7E) {
      return "(sin nombre)";
    }
  }
  return name.empty() ? "(sin nombre)" : name;
}

uint32_t HashName(const char* name) { return GameFunction<HashStringFn>(kHashStringRva)(name, kHashSeed); }

// Zona i de la configuración del director (RiotSquadAreaDef), o nullptr.
uint8_t* AreaAt(void* config, uint32_t index) {
  const uint32_t count = Field<uint32_t>(config, kConfigAreaCountOffset);
  auto* areas = Field<uint8_t*>(config, kConfigAreasOffset);
  return (areas && index < count) ? areas + index * kAreaDefSize : nullptr;
}

const char* AreaName(const uint8_t* area) { return *reinterpret_cast<const char* const*>(area + kAreaNameOffset); }

// Busca la zona cuyo nombre tiene ese hash.
uint8_t* FindArea(void* config, uint32_t hash) {
  const uint32_t count = Field<uint32_t>(config, kConfigAreaCountOffset);
  for (uint32_t i = 0; i < count; ++i) {
    uint8_t* area = AreaAt(config, i);
    if (AreaName(area) && HashName(AreaName(area)) == hash) {
      return area;
    }
  }
  return nullptr;
}

// Cada vez que el director entra en el paso 2 ("preparar ronda") necesita una
// zona y una misión. En Xbox las elegían la cabina y la votación; en PC nadie
// lo hace. Si falta la zona, elegimos la del .ini; si la zona no tiene
// "primera misión" disponible, convertimos una de sus misiones en primera.
void PrepareRound(void* manager) {
  if (!g_enabled) {
    return;
  }
  void* config = Field<void*>(manager, kRiotConfigOffset);
  if (!config || Field<uint32_t>(config, kConfigAreaCountOffset) == 0) {
    log::Warn("[Chaos] El director no tiene zonas configuradas; no puedo elegir");
    return;
  }

  auto& areaHash = Field<uint32_t>(manager, kRiotAreaHashOffset);
  uint8_t* area = areaHash != 0 ? FindArea(config, areaHash) : nullptr;
  if (!area) {
    const uint32_t count = Field<uint32_t>(config, kConfigAreaCountOffset);
    for (uint32_t i = 0; i < count; ++i) {
      log::Info("[Chaos] Zona {}: {}", i, ReadName(AreaName(AreaAt(config, i))));
    }
    const uint32_t index = static_cast<uint32_t>(g_areaIndex) < count ? static_cast<uint32_t>(g_areaIndex) : 0;
    area = AreaAt(config, index);
    if (!AreaName(area)) {
      log::Warn("[Chaos] La zona {} no tiene nombre", index);
      return;
    }
    areaHash = HashName(AreaName(area));
    log::Info("[Chaos] Nadie eligió zona: elijo la {} ({})", index, ReadName(AreaName(area)));
  }

  const uint32_t missionCount = *reinterpret_cast<uint32_t*>(area + kAreaMissionCountOffset);
  auto* missions = *reinterpret_cast<uint8_t**>(area + kAreaMissionsOffset);
  if (missionCount == 0 || !missions) {
    log::Warn("[Chaos] La zona {} no tiene misiones; el juego pasará a la defensa nocturna", ReadName(AreaName(area)));
    return;
  }
  auto typeOf = [&](uint32_t i) { return *reinterpret_cast<uint32_t*>(missions + i * kMissionDefSize + kMissionTypeOffset); };
  auto blockedOf = [&](uint32_t i) { return *(missions + i * kMissionDefSize + kMissionBlockedOffset); };
  auto nameOf = [&](uint32_t i) {
    return ReadName(*reinterpret_cast<const char**>(missions + i * kMissionDefSize + kMissionNameOffset));
  };
  bool hasFirst = false;
  for (uint32_t i = 0; i < missionCount; ++i) {
    log::Info("[Chaos] Misión {} de la zona: {} | tipo {} | bloqueada {}", i, nameOf(i), typeOf(i), blockedOf(i));
    hasFirst = hasFirst || (typeOf(i) == kMissionTypeFirst && blockedOf(i) == 0);
  }
  if (hasFirst) {
    log::Info("[Chaos] La zona ya tiene una primera misión disponible; no cambio nada");
    return;
  }
  auto rememberMission = [&](uint32_t i) {
    uint8_t* mission = missions + i * kMissionDefSize;
    g_currentMission = mission;
    Field<uint32_t>(manager, kRiotMissionHashOffset) = *reinterpret_cast<uint32_t*>(mission + kMissionHashOffset);
  };

  // Ninguna sirve como "primera": convertimos una misión normal (kMiddle) en
  // primera, solo en memoria y solo durante esta partida. Vamos rotando para
  // que cada ronda sea otra. Preferimos las que no están bloqueadas.
  for (int pass = 0; pass < 2; ++pass) {
    for (uint32_t step = 0; step < missionCount; ++step) {
      const uint32_t i = (g_nextMission + step) % missionCount;
      if (typeOf(i) != kMissionTypeMiddle || (pass == 0 && blockedOf(i) != 0)) {
        continue;
      }
      g_nextMission = i + 1;
      const auto mission = reinterpret_cast<uintptr_t>(missions + i * kMissionDefSize);
      if (!memory::SafeWriteValue(mission + kMissionTypeOffset, kMissionTypeFirst) ||
          !memory::SafeWriteValue(mission + kMissionBlockedOffset, uint8_t{0})) {
        log::Error("[Chaos] No pude modificar la misión {} ({})", i, nameOf(i));
        return;
      }
      rememberMission(i);
      log::Info("[Chaos] No había primera misión: uso la {} ({}) como primera; guion = {}", i, nameOf(i),
                ReadName(*reinterpret_cast<const char**>(missions + i * kMissionDefSize + kMissionScriptOffset)));
      return;
    }
  }
  log::Warn("[Chaos] No encontré ninguna misión normal en la zona; el juego irá a la defensa nocturna");
}

// Pregunta al gestor de misiones cómo va la misión que elegimos.
void LogMissionStatus() {
  void* missionManager = *reinterpret_cast<void**>(g_exeBase + kMissionManagerPtrRva);
  const char* script = *reinterpret_cast<const char**>(g_currentMission + kMissionScriptOffset);
  if (!missionManager || !script) {
    log::Warn("[Chaos] No hay gestor de misiones o la misión no tiene guion");
    return;
  }
  log::Info("[Chaos] Estado de la misión {} en el gestor: {}", ReadName(script),
            GameFunction<MissionStatusFn>(kMissionStatusRva)(missionManager, script));
}

// Observa al director y, al entrar en el paso 2, le prepara la ronda.
void RiotUpdateDetour(void* manager, float dt) {
  const int state = Field<int8_t>(manager, kRiotStateOffset);
  if (state != kRiotStateChooseArea) {
    g_preparedFor = nullptr;  // Al volver al paso 2 habrá que preparar otra ronda.
  } else if (g_preparedFor != manager) {
    g_preparedFor = manager;
    PrepareRound(manager);
  }
  g_originalRiotUpdate(manager, dt);
  const RiotSnapshot now = TakeSnapshot(manager);
  if (!(now == g_lastRiot)) {
    log::Info("[Chaos] Director 0x{:X}: estado {} -> {} | autoridad = {} | listo = {} | punto = 0x{:X} "
              "| posición copiada = {} | mundo ocupado = {}/{}",
              reinterpret_cast<uintptr_t>(manager), g_lastRiot.state, now.state, now.authority, now.ready,
              now.spawnTarget, now.teleportDone, now.worldBusyA, now.worldBusyB);
    if (now.state == 3 && g_lastRiot.state != 3 && g_currentMission) {
      LogMissionStatus();
    }
    g_lastRiot = now;
  }
}

template <size_t N>
bool InstallHook(const char* name, uintptr_t address, const std::array<uint8_t, N>& expected, const void* detour,
                 void** original) {
  switch (hook::HookFunction(address, expected, detour, original)) {
    case hook::CallHookResult::NotReady:
      return false;  // Lo intentamos otra vez en el siguiente Tick.
    case hook::CallHookResult::Installed:
      log::Info("[Chaos] Desvío de \"{}\" instalado", name);
      return true;
    case hook::CallHookResult::Failed:
      log::Error("[Chaos] No se pudo instalar el desvío de \"{}\"", name);
      return true;
  }
  return true;
}

}  // namespace

ChaosSquad::ChaosSquad(const memory::Module& exe, bool enabled, int areaIndex) : exe_(exe) {
  g_exeBase = exe.base;
  g_enabled = enabled;
  g_areaIndex = areaIndex;
  log::Info("[Chaos] Modo Chaos Squad {}", enabled ? "ACTIVADO (chaos_squad = 1)" : "desactivado; solo observo");
}

void ChaosSquad::Tick() {
  if (!startHooked_) {
    startHooked_ = InstallHook("empezar partida", exe_.base + kStartGameRva, kStartGameExpected,
                               reinterpret_cast<const void*>(&StartGameDetour),
                               reinterpret_cast<void**>(&g_originalStartGame));
  }
  if (!updateHooked_) {
    updateHooked_ = InstallHook("director de Chaos Squad", exe_.base + kRiotUpdateRva, kRiotUpdateExpected,
                                reinterpret_cast<const void*>(&RiotUpdateDetour),
                                reinterpret_cast<void**>(&g_originalRiotUpdate));
  }
}

}  // namespace so
