#include "mod/chaos_squad.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "mod/campaign_guard.hpp"
#include "mod/guest_world.hpp"
#include "mod/chaos_session.hpp"
#include "core/config.hpp"
#include "mod/menu_files.hpp"
#include "mod/menu_texts.hpp"
#include "mod/mission_rescue.hpp"
#include "mod/mission_world.hpp"
#include "mod/player_guard.hpp"
#include "mod/player_identity.hpp"
#include "mod/frame_events.hpp"
#include "mod/loot_watcher.hpp"
#include "mod/mission_start_guard.hpp"
#include "mod/solo_rules.hpp"
#include "mod/title_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <cstdint>

#include <windows.h>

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
// GameManagerRiotSquad_ChooseSpawn(manager, &actor, &matriz, actorGuardado, jugador):
// decide dónde aparece un jugador. Prueba en orden: un compañero, el último
// punto guardado, el punto de control de la misión y uno al azar.
constexpr uintptr_t kChooseSpawnRva = 0x559160;
constexpr std::array<uint8_t, 15> kChooseSpawnExpected{
    0x48, 0x89, 0x5C, 0x24, 0x10,  // mov [rsp+0x10], rbx
    0x4C, 0x89, 0x4C, 0x24, 0x20,  // mov [rsp+0x20], r9
    0x48, 0x89, 0x4C, 0x24, 0x08,  // mov [rsp+0x08], rcx
};
// El punto de control donde empieza la partida vive en dos sitios: el mundo
// (de ahí salen la aparición y qué parte de la ciudad se carga primero) y la
// partida en red (a donde nos devuelve el juego si nos caemos o nos mueve).
constexpr size_t kWorldStartPointOffset = 0x18350;
constexpr size_t kNetGameCheckpointOffset = 0x4D8;
constexpr uintptr_t kSetNetCheckpointRva = 0x12A48A0;  // (netGame, punto); solo el anfitrión.
constexpr std::array<uint8_t, 12> kSetNetCheckpointExpected{
    0x89, 0x54, 0x24, 0x10,                    // mov [rsp+0x10], edx
    0x53,                                      // push rbx
    0x48, 0x81, 0xEC, 0x40, 0x02, 0x00, 0x00,  // sub rsp, 0x240
};
constexpr uintptr_t kGetWorldStateRva = 0x125EB90;     // El mundo actual.
// La tabla de puntos de control del mundo y cómo buscar uno por su número.
constexpr size_t kWorldCheckpointTableOffset = 0x17400;
constexpr uintptr_t kFindCheckpointRva = 0x287440;
// HeroStateCheckpointWarp::Begin(estado, datos): el juego teletransporta a un
// jugador al punto de control datos+0x28.
constexpr uintptr_t kCheckpointWarpRva = 0x384770;
constexpr std::array<uint8_t, 20> kCheckpointWarpExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x6C, 0x24, 0x10,  // mov [rsp+0x10], rbp
    0x48, 0x89, 0x74, 0x24, 0x18,  // mov [rsp+0x18], rsi
    0x48, 0x89, 0x7C, 0x24, 0x20,  // mov [rsp+0x20], rdi
};
constexpr size_t kWarpTargetOffset = 0x28;
// Después de este paso ya terminó la primera misión de la ronda.
constexpr int kRiotStateFirstMission = 9;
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
// manager+0x100: hash de la misión en curso. Solo lo LEEMOS: el juego lo cambia
// él mismo al empezar una misión.
constexpr size_t kRiotMissionHashOffset = 0x100;
// Gestor de misiones del juego (puntero global) y su consulta de estado.
constexpr uintptr_t kMissionManagerPtrRva = 0x41FB948;
constexpr uintptr_t kMissionStatusRva = 0x1241170;
// HashString(texto, semilla): el mismo hash que usa el juego para comparar nombres.
constexpr uintptr_t kHashStringRva = 0x1E42290;
constexpr uint32_t kHashSeed = 0xEDB88320;
// La opción "-area NOMBRE" de la línea de comandos: el juego guarda aquí los
// nombres (char*[16]) y cuántos hay. Al crear la partida los copia a la lista
// de zonas activas, y de esa lista el director saca zona, misión y punto de
// aparición. En Xbox la llenaba el emparejamiento; en PC se queda vacía.
constexpr uintptr_t kAreaOptionNamesRva = 0x41EB200;
constexpr uintptr_t kAreaOptionCountRva = 0x41EB17C;
constexpr std::array<const char*, 6> kAreaNames{"Area1", "Area2", "Area3", "Area4", "Area5", "Area6"};
constexpr int kDistrictsWithMissions = 4;  // Area5 y Area6 no traen misiones de Chaos Squad.
// La lista de zonas activas de la partida: GetNetGame() y GetActiveAreas(netGame, &cuántas).
constexpr uintptr_t kGetNetGameRva = 0x12A3230;
constexpr uintptr_t kGetActiveAreasRva = 0x12A3240;
// Las dos llamadas con las que la campaña fija esa lista: (netGame, nombres, cuántos).
constexpr uintptr_t kSetInitialAreasRva = 0x12A49D0;  // La copia inicial.
constexpr uintptr_t kSetActiveAreasRva = 0x12A4EA0;   // La que se comparte por red (solo el anfitrión).
// Lo que el director prepara él solo cuando sí hay una zona activa.
constexpr size_t kRiotSpawnTargetOffset = 0xA8;      // Punto de aparición del equipo (0 = ninguno).
constexpr size_t kRiotMissionsLeftOffset = 0xF8;     // Misiones que faltan para la defensa nocturna.
constexpr size_t kRiotNextMissionOffset = 0x128;     // Hash de la siguiente misión (0 = ninguna).
// La actualización solo avanza si estas dos comprobaciones dan "sí".
constexpr size_t kIsAuthorityVtableSlot = 0x30 / 8;  // manager->vtable[6]()
constexpr uintptr_t kRiotReadyRva = 0x55DC40;        // RiotSquad_IsReady()

constexpr int kGameTypeCampaign = 0;
constexpr int kGameTypeChaosSquad = 1;

using StartGameFn = void (*)(void* lobby, int gameType, bool showPrompt);
using GetWorldFn = void* (*)(void* worldList, int index, int gameType);
using GetGameTypeFn = int (*)();

using RiotUpdateFn = void (*)(void* manager, float dt);
using player_guard::Matrix;
using ChooseSpawnFn = void* (*)(void* manager, uint64_t* actor, Matrix* where, uint64_t savedActor, void* player);
using GetWorldStateFn = void* (*)();
using SetNetCheckpointFn = bool (*)(void* netGame, uint32_t checkpoint);
using FindCheckpointFn = const float* (*)(void* table, uint32_t checkpoint);
using CheckpointWarpFn = void* (*)(void* state, void* data, void* unused1, void* unused2);
using BoolMethodFn = bool (*)(void* self);
using BoolFn = bool (*)();
using MissionStatusFn = int (*)(void* missionManager, const char* script);
using GetNetGameFn = void* (*)();
using SetAreasFn = void (*)(void* netGame, const char* const* names, int count);
using GetActiveAreasFn = const uint32_t* (*)(void* netGame, int* count);
using HashStringFn = uint32_t (*)(const char* text, uint32_t seed);

uintptr_t g_exeBase = 0;
RiotUpdateFn g_originalRiotUpdate = nullptr;
ChooseSpawnFn g_originalChooseSpawn = nullptr;
CheckpointWarpFn g_originalCheckpointWarp = nullptr;
SetNetCheckpointFn g_originalSetNetCheckpoint = nullptr;
void* g_startPointSetFor = nullptr;  // Director al que ya le pusimos el punto de inicio.
int g_areaIndex = 0;
bool g_areaSelectedByUs = false;  // La opción "-area" la pusimos nosotros.
void* g_preparedFor = nullptr;  // Director al que ya preparamos la ronda (en este paso 2).
uint32_t g_nextMission = 0;     // Siguiente misión a elegir (vamos en orden).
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

uint32_t HashName(const char* name) { return GameFunction<HashStringFn>(kHashStringRva)(name, kHashSeed); }

// Hace lo mismo que arrancar el juego con "-area NOMBRE". Si la línea de
// comandos ya trae esa opción, la respetamos.
void SelectArea() {
  auto& count = *reinterpret_cast<int*>(g_exeBase + kAreaOptionCountRva);
  auto* names = reinterpret_cast<const char**>(g_exeBase + kAreaOptionNamesRva);
  if (count != 0 && !g_areaSelectedByUs) {
    return;
  }
  const size_t index = static_cast<size_t>(g_areaIndex) < kAreaNames.size() ? static_cast<size_t>(g_areaIndex) : 0;
  names[0] = kAreaNames[index];
  count = 1;
  g_areaSelectedByUs = true;
  log::Info("[Chaos] Zona pedida al juego: {} (como la opción -area)", kAreaNames[index]);
}

// La campaña no debe heredar la zona de Chaos Squad de una partida anterior.
void ClearSelectedArea() {
  if (g_areaSelectedByUs) {
    *reinterpret_cast<int*>(g_exeBase + kAreaOptionCountRva) = 0;
    g_areaSelectedByUs = false;
  }
}

int CountActiveAreas() {
  int count = 0;
  if (void* netGame = GameFunction<GetNetGameFn>(kGetNetGameRva)()) {
    GameFunction<GetActiveAreasFn>(kGetActiveAreasRva)(netGame, &count);
  }
  return count;
}

// Si la partida se creó antes de que pidiéramos la zona, su lista sigue vacía o con
// el distrito de la vez anterior: la llenamos igual que lo hace el juego en la campaña.
void EnsureActiveArea() {
  void* netGame = GameFunction<GetNetGameFn>(kGetNetGameRva)();
  const auto* names = reinterpret_cast<const char* const*>(g_exeBase + kAreaOptionNamesRva);
  const int count = *reinterpret_cast<const int*>(g_exeBase + kAreaOptionCountRva);
  if (!netGame || count <= 0) {
    return;
  }
  int active = 0;
  const uint32_t* areas = GameFunction<GetActiveAreasFn>(kGetActiveAreasRva)(netGame, &active);
  if (active > 0 && (!g_areaSelectedByUs || areas[0] == HashName(names[0]))) {
    return;
  }
  GameFunction<SetAreasFn>(kSetInitialAreasRva)(netGame, names, count);
  GameFunction<SetAreasFn>(kSetActiveAreasRva)(netGame, names, count);
  log::Info("[Chaos] La partida ya existía con otras zonas ({}); le puse {} (ahora tiene {})", active, names[0], CountActiveAreas());
}

// ¿Esta partida debe ser de Chaos Squad? Sí, si el jugador lo eligió en el menú.
// Si no pudimos poner la opción en el menú, como antes: siempre que esté activado.
bool WantsChaosSquad() {
  const bool requested = chaos_session::TakeRequest();
  return chaos_session::Enabled() && (requested || !title_menu::Ready());
}

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

// La sala del menú principal repite sola el inicio si algo aún no está listo.
constexpr size_t kStartRetryOffset = 0xBC;
constexpr size_t kStartWaitingOffset = 0xBD;

// Al terminar la ronda, el juego vuelve a la campaña él solo, sin pasar por StartGame.
void FollowGameType() {
  if (chaos_session::Active() && GameFunction<GetGameTypeFn>(kGetGameTypeRva)() == kGameTypeCampaign) {
    log::Info("[Chaos] El juego volvió a la campaña");
    chaos_session::SetActive(false);
    ClearSelectedArea();
  }
}

// El juego llama aquí (en su propio hilo) cuando va a empezar una partida.
void StartGameDetour(void* lobby, int gameType, bool showPrompt) {
  log::Info("[Chaos] El juego va a empezar una partida de tipo {} ({})", gameType, GameTypeName(gameType));
  if (gameType == kGameTypeCampaign && WantsChaosSquad()) {
    void* worldList = reinterpret_cast<void*>(g_exeBase + kWorldListRva);
    void* world = GameFunction<GetWorldFn>(kGetWorldRva)(worldList, 0, kGameTypeChaosSquad);
    if (world) {
      log::Info("[Chaos] Hay mundo de Chaos Squad (0x{:X}); cambio la partida a Chaos Squad",
                reinterpret_cast<uintptr_t>(world));
      gameType = kGameTypeChaosSquad;
      SelectArea();
      mission_world::BeginRound();
    } else {
      log::Warn("[Chaos] El juego no tiene ningún mundo de Chaos Squad cargado; sigo con la campaña");
    }
  }
  const bool isChaos = gameType == kGameTypeChaosSquad;
  chaos_session::SetActive(isChaos);
  if (!isChaos) {
    ClearSelectedArea();
  }
  g_originalStartGame(lobby, gameType, showPrompt);
  if (isChaos) {
    EnsureActiveArea();
    if (Field<uint8_t>(lobby, kStartRetryOffset) != 0 || Field<uint8_t>(lobby, kStartWaitingOffset) != 0) {
      // El juego aún no puede empezar y lo repetirá solo, pero como campaña: que
      // el siguiente intento también sea de Chaos Squad.
      log::Info("[Chaos] El juego va a repetir el inicio; sigue siendo Chaos Squad");
      chaos_session::Request();
    }
  }
  log::Info("[Chaos] Tipo de partida tras empezar: {}", GameFunction<GetGameTypeFn>(kGetGameTypeRva)());
}

// Lo que vimos en la última vuelta, para escribir en el log solo los cambios.
struct RiotSnapshot {
  void* manager = nullptr;
  int state = -1;
  bool authority = false;
  bool ready = false;
  int activeAreas = 0;         // Zonas activas de la partida (0 = nadie eligió ninguna).
  uint32_t area = 0;           // Zona del director (hash).
  uint32_t currentMission = 0;  // Misión en curso (hash).
  uint32_t nextMission = 0;    // Siguiente misión (hash).
  uint32_t missionsLeft = 0;
  uint32_t spawnTarget = 0;    // Punto de inicio de la misión.
  uint32_t worldStart = 0;     // Punto de inicio del mundo.
  uint32_t netCheckpoint = 0;  // Punto de control de la partida.
  bool operator==(const RiotSnapshot&) const = default;
};
RiotSnapshot g_lastRiot;

RiotSnapshot TakeSnapshot(void* manager) {
  RiotSnapshot now;
  now.manager = manager;
  now.state = Field<int8_t>(manager, kRiotStateOffset);
  auto** vtable = *reinterpret_cast<void***>(manager);
  now.authority = reinterpret_cast<BoolMethodFn>(vtable[kIsAuthorityVtableSlot])(manager);
  now.ready = GameFunction<BoolFn>(kRiotReadyRva)();
  now.activeAreas = CountActiveAreas();
  now.area = Field<uint32_t>(manager, kRiotAreaHashOffset);
  now.currentMission = Field<uint32_t>(manager, kRiotMissionHashOffset);
  now.nextMission = Field<uint32_t>(manager, kRiotNextMissionOffset);
  now.missionsLeft = Field<uint32_t>(manager, kRiotMissionsLeftOffset);
  now.spawnTarget = Field<uint32_t>(manager, kRiotSpawnTargetOffset);
  if (void* world = GameFunction<GetWorldStateFn>(kGetWorldStateRva)()) {
    now.worldStart = Field<uint32_t>(world, kWorldStartPointOffset);
  }
  if (void* netGame = GameFunction<GetNetGameFn>(kGetNetGameRva)()) {
    now.netCheckpoint = Field<uint32_t>(netGame, kNetGameCheckpointOffset);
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

// Busca en todas las zonas la misión con ese hash.
uint8_t* FindMission(void* config, uint32_t hash) {
  for (uint32_t a = 0; a < Field<uint32_t>(config, kConfigAreaCountOffset); ++a) {
    uint8_t* area = AreaAt(config, a);
    auto* missions = area ? Field<uint8_t*>(area, kAreaMissionsOffset) : nullptr;
    const uint32_t count = missions ? Field<uint32_t>(area, kAreaMissionCountOffset) : 0;
    for (uint32_t i = 0; i < count; ++i) {
      uint8_t* mission = missions + i * kMissionDefSize;
      if (Field<uint32_t>(mission, kMissionHashOffset) == hash) {
        return mission;
      }
    }
  }
  return nullptr;
}

// Plan B para el paso 2 ("preparar ronda"). Lo normal es que el juego ya haya
// elegido zona y misión gracias a SelectArea(); entonces no tocamos nada.
// Si no lo hizo: si falta la zona, elegimos la del .ini; si la zona no tiene
// "primera misión" disponible, convertimos una de sus misiones en primera.
void PrepareRound(void* manager) {
  if (!chaos_session::Active()) {
    return;
  }
  void* config = Field<void*>(manager, kRiotConfigOffset);
  if (!config || Field<uint32_t>(config, kConfigAreaCountOffset) == 0) {
    log::Warn("[Chaos] El director no tiene zonas configuradas; no puedo elegir");
    return;
  }

  auto& areaHash = Field<uint32_t>(manager, kRiotAreaHashOffset);
  if (areaHash != 0 && Field<uint32_t>(manager, kRiotNextMissionOffset) != 0) {
    log::Info("[Chaos] El juego ya preparó la ronda él solo; no cambio nada");
    return;
  }
  log::Warn("[Chaos] El juego no preparó la ronda; uso el plan B");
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
      log::Info("[Chaos] No había primera misión: uso la {} ({}) como primera; guion = {}", i, nameOf(i),
                ReadName(*reinterpret_cast<const char**>(missions + i * kMissionDefSize + kMissionScriptOffset)));
      return;
    }
  }
  log::Warn("[Chaos] No encontré ninguna misión normal en la zona; el juego irá a la defensa nocturna");
}

// El guion de una misión, o nullptr si no hay misión con ese hash.
const char* ScriptOf(void* manager, uint32_t hash) {
  void* config = Field<void*>(manager, kRiotConfigOffset);
  uint8_t* mission = (config && hash != 0) ? FindMission(config, hash) : nullptr;
  return mission ? Field<const char*>(mission, kMissionScriptOffset) : nullptr;
}

// Apunta en el log una misión: su nombre, su guion y cómo va según el gestor de misiones.
void LogMission(void* manager, const char* label, uint32_t hash) {
  void* config = Field<void*>(manager, kRiotConfigOffset);
  uint8_t* mission = (config && hash != 0) ? FindMission(config, hash) : nullptr;
  if (!mission) {
    log::Info("[Chaos] {}: ninguna (0x{:X})", label, hash);
    return;
  }
  const char* script = Field<const char*>(mission, kMissionScriptOffset);
  void* missionManager = *reinterpret_cast<void**>(g_exeBase + kMissionManagerPtrRva);
  const int status = (missionManager && script) ? GameFunction<MissionStatusFn>(kMissionStatusRva)(missionManager, script) : -1;
  log::Info("[Chaos] {}: {} | guion {} | estado en el gestor {}", label,
            ReadName(Field<const char*>(mission, kMissionNameOffset)), ReadName(script), status);
}

// Hace que toda la partida empiece en ese punto: la zona que se carga, dónde
// aparecemos y a dónde nos devuelve el juego. El director lo intenta él solo,
// pero lo hace antes de que el mundo esté cargado y el juego lo ignora.
void SetStartPoint(uint32_t checkpoint) {
  if (void* world = GameFunction<GetWorldStateFn>(kGetWorldStateRva)()) {
    Field<uint32_t>(world, kWorldStartPointOffset) = checkpoint;
  }
  if (void* netGame = GameFunction<GetNetGameFn>(kGetNetGameRva)()) {
    GameFunction<SetNetCheckpointFn>(kSetNetCheckpointRva)(netGame, checkpoint);
  }
}

// Apunta quién cambia el punto de control de la partida (la dirección dentro
// de Sunset.exe desde donde se pidió), para saber qué nos mueve de sitio.
bool SetNetCheckpointDetour(void* netGame, uint32_t checkpoint) {
  void* callers[3] = {};
  RtlCaptureStackBackTrace(1, 3, callers, nullptr);
  auto rva = [&](int i) { return callers[i] ? reinterpret_cast<uintptr_t>(callers[i]) - g_exeBase : 0; };
  log::Info("[Chaos] Punto de la partida: 0x{:X} -> 0x{:X} | pedido desde +0x{:X}, +0x{:X}, +0x{:X}",
            Field<uint32_t>(netGame, kNetGameCheckpointOffset), checkpoint, rva(0), rva(1), rva(2));
  return g_originalSetNetCheckpoint(netGame, checkpoint);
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
  if (state != 0) {
    g_startPointSetFor = nullptr;
  } else if (chaos_session::Active() && g_startPointSetFor != manager) {
    // Paso 0: el mundo se está cargando. Es el momento de decir dónde empezamos.
    if (const uint32_t target = Field<uint32_t>(manager, kRiotSpawnTargetOffset)) {
      g_startPointSetFor = manager;
      SetStartPoint(target);
      log::Info("[Chaos] La partida empezará en el punto de la misión (0x{:X})", target);
    }
  }
  g_originalRiotUpdate(manager, dt);
  player_guard::Update(dt);
  mission_rescue::Update(ScriptOf(manager, Field<uint32_t>(manager, kRiotMissionHashOffset)));
  const RiotSnapshot now = TakeSnapshot(manager);
  if (!(now == g_lastRiot)) {
    log::Info("[Chaos] Director 0x{:X}: estado {} -> {} | autoridad = {} | listo = {} | zonas activas = {} "
              "| zona = 0x{:X} | faltan {} misiones | punto = 0x{:X} | inicio del mundo = 0x{:X} | punto de la partida = 0x{:X}",
              reinterpret_cast<uintptr_t>(manager), g_lastRiot.state, now.state, now.authority, now.ready,
              now.activeAreas, now.area, now.missionsLeft, now.spawnTarget, now.worldStart, now.netCheckpoint);
    if (now.currentMission != g_lastRiot.currentMission) {
      LogMission(manager, "Misión en curso", now.currentMission);
    }
    if (now.nextMission != g_lastRiot.nextMission) {
      LogMission(manager, "Siguiente misión", now.nextMission);
    }
    g_lastRiot = now;
  }
}

// Un invitado carga la ciudad alrededor del anfitrión. Si el juego lo quería lejos de
// ahí, no habría suelo y caería para siempre: aparece junto al anfitrión.
constexpr float kLoadedRadius = 60.0F;  // Metros.
void MoveToLoadedCity(Matrix& where) {
  const auto start = guest_world::TakeStart();
  if (!start || std::hypot((*start)[0] - where[12], (*start)[2] - where[14]) < kLoadedRadius) {
    return;
  }
  log::Info("[Unirse] Ese lugar está lejos de la ciudad cargada; aparezco junto al anfitrión, en ({:.1f}, {:.1f}, {:.1f})",
            (*start)[0], (*start)[1], (*start)[2]);
  std::ranges::copy(*start, where.begin() + 12);
}

// El juego decide dónde aparece un jugador. La primera vez nos aseguramos de que
// use el punto de inicio; al reaparecer respetamos el que haya guardado la misión.
void* ChooseSpawnDetour(void* manager, uint64_t* actor, Matrix* where, uint64_t savedActor, void* player) {
  const uint32_t target = Field<uint32_t>(manager, kRiotSpawnTargetOffset);
  const int state = Field<int8_t>(manager, kRiotStateOffset);
  if (chaos_session::Active() && target != 0 && savedActor == 0 && state <= kRiotStateFirstMission) {
    SetStartPoint(target);
  }
  void* result = g_originalChooseSpawn(manager, actor, where, savedActor, player);
  log::Info("[Chaos] Aparición en ({:.1f}, {:.1f}, {:.1f}) | punto guardado = 0x{:X} | punto de la misión = 0x{:X} | estado {}",
            (*where)[12], (*where)[13], (*where)[14], savedActor, target, state);
  MoveToLoadedCity(*where);
  player_guard::OnSpawn(*where);
  return result;
}

// Apunta cada vez que el juego teletransporta a un jugador a un punto de control.
void* CheckpointWarpDetour(void* state, void* data, void* unused1, void* unused2) {
  const uint32_t checkpoint = Field<uint32_t>(data, kWarpTargetOffset);
  void* world = GameFunction<GetWorldStateFn>(kGetWorldStateRva)();
  const float* position =
      world ? GameFunction<FindCheckpointFn>(kFindCheckpointRva)(static_cast<uint8_t*>(world) + kWorldCheckpointTableOffset, checkpoint)
            : nullptr;
  if (position) {
    log::Info("[Chaos] El juego teletransporta a un jugador al punto 0x{:X} ({:.1f}, {:.1f}, {:.1f})", checkpoint, position[0],
              position[1], position[2]);
  } else {
    log::Info("[Chaos] El juego teletransporta a un jugador al punto 0x{:X} (no está en la tabla)", checkpoint);
  }
  return g_originalCheckpointWarp(state, data, unused1, unused2);
}

}  // namespace

ChaosSquad::ChaosSquad(const memory::Module& exe, bool enabled, int areaIndex) : exe_(exe) {
  g_exeBase = exe.base;
  g_areaIndex = areaIndex < kDistrictsWithMissions ? areaIndex : 0;
  chaos_session::Init(enabled);
  mission_rescue::Init(exe.base);
  mission_world::Init(exe.base);
  player_guard::Init(exe.base);
  campaign_guard::Init(exe.base);
  title_menu::Init(exe.base);
  menu_files::Watch("riotvotetocontinue", [] {
    log::Info("[Chaos] Terminó la ronda: votación para jugar otra. El siguiente mundo empieza ronda nueva");
    mission_world::BeginRound();
  });
  frame_events::Subscribe(&FollowGameType);
  mission_start_guard::Init(exe.base);
  loot_watcher::Init(exe.base);
  solo_rules::Init(exe.base);
  menu_texts::Init(exe.base);
  player_identity::Init(exe.base);
  log::Info("[Chaos] Modo Chaos Squad {}", enabled ? "ACTIVADO (chaos_squad = 1): se elige en el menú principal" : "desactivado; solo observo");
}

int District() { return g_areaIndex + 1; }

void NextDistrict() {
  g_areaIndex = (g_areaIndex + 1) % kDistrictsWithMissions;
  SaveChaosArea(g_areaIndex);
  log::Info("[Chaos] Distrito elegido en el menú: {}", kAreaNames[g_areaIndex]);
}

void ChaosSquad::Tick() {
  title_menu::Tick();
  solo_rules::Tick();
  mission_start_guard::Tick();
  loot_watcher::Tick();
  menu_texts::Tick();
  player_identity::Tick();
  if (!startHooked_) {
    startHooked_ = hook::Install("Chaos", "empezar partida", exe_.base + kStartGameRva, kStartGameExpected, &StartGameDetour, &g_originalStartGame);
  }
  if (!updateHooked_) {
    updateHooked_ = hook::Install("Chaos", "director de Chaos Squad", exe_.base + kRiotUpdateRva, kRiotUpdateExpected, &RiotUpdateDetour, &g_originalRiotUpdate);
  }
  if (!spawnHooked_) {
    spawnHooked_ = hook::Install("Chaos", "elegir aparición", exe_.base + kChooseSpawnRva, kChooseSpawnExpected, &ChooseSpawnDetour, &g_originalChooseSpawn);
  }
  if (!warpHooked_) {
    warpHooked_ = hook::Install("Chaos", "teletransporte", exe_.base + kCheckpointWarpRva, kCheckpointWarpExpected, &CheckpointWarpDetour, &g_originalCheckpointWarp);
  }
  if (!checkpointHooked_) {
    checkpointHooked_ = hook::Install("Chaos", "punto de la partida", exe_.base + kSetNetCheckpointRva, kSetNetCheckpointExpected, &SetNetCheckpointDetour, &g_originalSetNetCheckpoint);
  }
  if (!playerWarpHooked_) {
    playerWarpHooked_ = hook::Install("Chaos", "teletransporte de guion", exe_.base + player_guard::kWarpRva, player_guard::kWarpExpected, &player_guard::WarpDetour, &player_guard::g_originalWarp);
  }
  if (!saveHooked_) {
    saveHooked_ = hook::Install("Chaos", "guardado de misiones", exe_.base + campaign_guard::kSaveMissionsRva, campaign_guard::kSaveMissionsExpected, &campaign_guard::SaveMissionsDetour, &campaign_guard::g_originalSaveMissions);
  }
  if (!missionsHooked_) {
    missionsHooked_ = hook::Install("Chaos", "ciudad completada", exe_.base + mission_world::kWorldStartRva, mission_world::kWorldStartExpected, &mission_world::WorldStartDetour, &mission_world::g_originalWorldStart);
  }
}

}  // namespace so
