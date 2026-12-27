#include "mod/chaos_squad.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"

#include <array>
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
// HashString(texto, semilla): el mismo hash que usa el juego para comparar nombres.
constexpr uintptr_t kHashStringRva = 0x1E42290;
constexpr uint32_t kHashSeed = 0xEDB88320;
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
using HashStringFn = uint32_t (*)(const char* text, uint32_t seed);

uintptr_t g_exeBase = 0;
RiotUpdateFn g_originalRiotUpdate = nullptr;
bool g_enabled = false;
int g_areaIndex = 0;
void* g_areaChosenFor = nullptr;  // Director al que ya le elegimos zona.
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

// Lo que vimos en la última vuelta, para escribir en el log solo los cambios.
struct RiotSnapshot {
  void* manager = nullptr;
  int state = -1;
  bool authority = false;
  bool ready = false;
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
  return now;
}

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

// Si el director espera una zona y nadie la eligió, elegimos la del .ini.
void ChooseAreaIfMissing(void* manager) {
  if (!g_enabled || g_areaChosenFor == manager || Field<int8_t>(manager, kRiotStateOffset) != kRiotStateChooseArea ||
      Field<uint32_t>(manager, kRiotAreaHashOffset) != 0) {
    return;
  }
  g_areaChosenFor = manager;  // Solo una vez por partida, salga bien o mal.
  void* config = Field<void*>(manager, kRiotConfigOffset);
  if (!config) {
    log::Warn("[Chaos] El director no tiene configuración; no puedo elegir zona");
    return;
  }
  const uint32_t count = Field<uint32_t>(config, kConfigAreaCountOffset);
  auto* areas = Field<uint8_t*>(config, kConfigAreasOffset);
  if (count == 0 || !areas) {
    log::Warn("[Chaos] La configuración de Chaos Squad no tiene zonas");
    return;
  }
  for (uint32_t i = 0; i < count; ++i) {
    const char* name = *reinterpret_cast<const char**>(areas + i * kAreaDefSize + kAreaNameOffset);
    log::Info("[Chaos] Zona {}: {}", i, name ? name : "(sin nombre)");
  }
  const uint32_t index = static_cast<uint32_t>(g_areaIndex) < count ? static_cast<uint32_t>(g_areaIndex) : 0;
  const char* name = *reinterpret_cast<const char**>(areas + index * kAreaDefSize + kAreaNameOffset);
  if (!name) {
    log::Warn("[Chaos] La zona {} no tiene nombre", index);
    return;
  }
  Field<uint32_t>(manager, kRiotAreaHashOffset) = GameFunction<HashStringFn>(kHashStringRva)(name, kHashSeed);
  log::Info("[Chaos] Nadie eligió zona: elijo la {} ({})", index, name);
}

// Observa al director y, si hace falta, le elige la zona.
void RiotUpdateDetour(void* manager, float dt) {
  ChooseAreaIfMissing(manager);
  g_originalRiotUpdate(manager, dt);
  const RiotSnapshot now = TakeSnapshot(manager);
  if (!(now == g_lastRiot)) {
    log::Info("[Chaos] Director 0x{:X}: estado {} -> {} | autoridad = {} | listo = {}",
              reinterpret_cast<uintptr_t>(manager), g_lastRiot.state, now.state, now.authority, now.ready);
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
