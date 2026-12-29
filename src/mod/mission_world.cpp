#include "mod/mission_world.hpp"
#include "mod/chaos_session.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "mod/campaign_guard.hpp"

#include <algorithm>
#include <atomic>
#include <string>
#include <string_view>
#include <vector>

namespace so::mission_world {

const uintptr_t kWorldStartRva = 0x2C9A00;
const std::array<uint8_t, 7> kWorldStartExpected{
    0x40, 0x57,                    // push rdi
    0xB8, 0x20, 0x10, 0x00, 0x00,  // mov eax, 0x1020
};
void (*g_originalWorldStart)(void*) = nullptr;

namespace {

// La parte de OnWorldStart común a todos los modos: decide la versión de la
// ciudad de cada misión y la carga.
constexpr uintptr_t kLoadMissionZonesRva = 0x1243980;
constexpr uintptr_t kGetGameTypeRva = 0x12AA140;
constexpr int kGameTypeChaosSquad = 1;

// GetPreviousMissions(orden, hash, salida, máximo): las misiones que van antes de esa.
constexpr uintptr_t kGetPreviousMissionsRva = 0x2CED80;
constexpr size_t kMissionOrderOffset = 0x81818;  // gestor+0x81818: el orden de misiones
constexpr size_t kMissionOrderCountOffset = 0x414;
constexpr int kMaxPreviousMissions = 1024;
constexpr size_t kConfigUnlockMissionOffset = 0x224;  // config+0x224: misión que desbloquea Chaos Squad

// Lista de misiones del gestor.
constexpr size_t kMissionsOffset = 0x20;
constexpr size_t kMissionCountOffset = 0x28;
constexpr size_t kSavedStateOffset = 0x4D698;  // gestor+0x4D698: estados guardados (0, 1 en curso, 2 completada)
constexpr size_t kMissionAssetNameOffset = 0x18;

struct MissionEntry {
  uint8_t* asset;
  uint32_t hash;
  uint32_t unknown[4];
  uint32_t cityVersion;  // 1 = sin empezar, 2 = en curso, 3 = completada
  uint64_t unknown2;
  uint8_t forceCompleted;  // El juego lo usa para cargar la versión completada.
  uint8_t unknown3[7];
};
static_assert(sizeof(MissionEntry) == 0x30);
static_assert(offsetof(MissionEntry, cityVersion) == 0x1C);
static_assert(offsetof(MissionEntry, forceCompleted) == 0x28);

// DeactivateMission(gestor, nombre): la deja como "sin empezar" (solo el anfitrión).
constexpr uintptr_t kDeactivateMissionRva = 0x123F490;

// La tabla de archivos de configuración ya cargados. Se busca por el hash de la
// ruta: claves[i] == hash, y entonces la ficha es fichas + índices[i] * tamaño.
constexpr uintptr_t kHashPathRva = 0x1E42770;  // HashPath(&salida, ruta)
constexpr uintptr_t kConfigKeysRva = 0x37A6770;
constexpr uintptr_t kConfigIndicesRva = 0x37A6778;
constexpr uintptr_t kConfigSlotsRva = 0x37A6784;
constexpr uintptr_t kConfigRecordsRva = 0x37A67A0;
constexpr uintptr_t kConfigRecordSizeRva = 0x37A67A8;
constexpr size_t kConfigRecordDataOffset = 0x38;
constexpr const char* kRiotConfigPath = "configs/GameManagerRiotSquadConfig/GameManagerRiotSquadConfig.config";

constexpr int kSavedNotStarted = 0;
constexpr int kSavedActive = 1;
constexpr std::string_view kCollectiblePrefix = "COLL_";  // Coleccionables: siempre están en curso y no estorban.

// Los guiones de Chaos Squad empiezan por RS_ (Riot Squad) o CS_ (los de los DLC).
bool IsRiotMission(std::string_view name) { return name.starts_with("RS_") || name.starts_with("CS_"); }

uintptr_t g_exeBase = 0;
std::atomic<bool> g_newRound{true};

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

std::string MissionName(const MissionEntry& mission) {
  char buffer[64] = {};
  const char* text = mission.asset ? Field<const char*>(mission.asset, kMissionAssetNameOffset) : nullptr;
  if (!text || !memory::SafeCopy(reinterpret_cast<uintptr_t>(text), buffer, sizeof(buffer) - 1)) {
    return "(sin nombre)";
  }
  return buffer;
}

template <class T>
T Global(uintptr_t rva) {
  return *reinterpret_cast<T*>(g_exeBase + rva);
}

// Busca la configuración de Chaos Squad entre las ya cargadas, o nullptr.
void* FindRiotConfig() {
  uint32_t hash = 0;
  reinterpret_cast<uint32_t* (*)(uint32_t*, const char*)>(g_exeBase + kHashPathRva)(&hash, kRiotConfigPath);
  const auto* keys = Global<const uint32_t*>(kConfigKeysRva);
  const auto* indices = Global<const int32_t*>(kConfigIndicesRva);
  const auto slots = Global<uint32_t>(kConfigSlotsRva);
  auto* records = Global<uint8_t*>(kConfigRecordsRva);
  if (hash == 0 || !keys || !indices || !records || slots == 0) {
    return nullptr;
  }
  for (uint32_t step = 0; step < slots; ++step) {
    const uint32_t slot = (hash % slots + step) % slots;
    if (keys[slot] == 0) {
      return nullptr;  // Un hueco vacío: no está.
    }
    if (keys[slot] == hash) {
      return Field<void*>(records + indices[slot] * Global<int64_t>(kConfigRecordSizeRva), kConfigRecordDataOffset);
    }
  }
  return nullptr;
}

// Las misiones que el propio juego daría por completadas; vacío si no puede saberlo.
std::vector<uint32_t> PreviousMissions(void* manager) {
  void* riotConfig = FindRiotConfig();
  void* order = static_cast<uint8_t*>(manager) + kMissionOrderOffset;
  const int known = Field<int>(order, kMissionOrderCountOffset);
  log::Info("[Misiones] Orden de misiones: {} relaciones cargadas | configuración de Chaos Squad: {}", known,
            riotConfig ? "sí" : "no");
  if (known <= 0 || !riotConfig) {
    return {};
  }
  std::vector<uint32_t> hashes(kMaxPreviousMissions);
  const auto getPrevious = reinterpret_cast<int (*)(void*, uint32_t, uint32_t*, int)>(g_exeBase + kGetPreviousMissionsRva);
  const int count = getPrevious(order, Field<uint32_t>(riotConfig, kConfigUnlockMissionOffset), hashes.data(), kMaxPreviousMissions);
  hashes.resize(std::clamp(count, 0, kMaxPreviousMissions));
  return hashes;
}

// Si sales a mitad de una ronda, tu partida guarda sus misiones como "en
// curso" y en la siguiente ronda arrancan todas a la vez. La peor es la defensa
// nocturna: te lleva a la base y levanta el muro. Empezamos siempre de cero.
void ResetRiotMissions(void* manager, const MissionEntry* missions, int count, const int* savedStates) {
  const auto deactivate = reinterpret_cast<void (*)(void*, const char*)>(g_exeBase + kDeactivateMissionRva);
  for (int i = 0; i < count; ++i) {
    const std::string name = MissionName(missions[i]);
    if (!IsRiotMission(name) || savedStates[i] == kSavedNotStarted) {
      continue;
    }
    const int before = savedStates[i];
    // Pasamos el texto del propio juego, por si guarda el puntero para después.
    deactivate(manager, Field<const char*>(missions[i].asset, kMissionAssetNameOffset));
    log::Info("[Misiones] Misión de Chaos Squad de otra ronda: {} | estado {} -> {}", name, before, savedStates[i]);
  }
}

bool RiotMissionActive(const MissionEntry* missions, int count, const int* savedStates) {
  for (int i = 0; i < count; ++i) {
    if (savedStates[i] == kSavedActive && IsRiotMission(MissionName(missions[i]))) {
      return true;
    }
  }
  return false;
}

void ForceFinishedCity(void* manager) {
  auto* missions = Field<MissionEntry*>(manager, kMissionsOffset);
  const int count = Field<int>(manager, kMissionCountOffset);
  void* saved = Field<void*>(manager, kSavedStateOffset);
  const int* savedStates = saved ? *static_cast<int**>(saved) : nullptr;
  if (!missions || count <= 0 || !savedStates) {
    log::Warn("[Misiones] El gestor aún no tiene misiones; no cambio nada");
    return;
  }

  if (g_newRound.exchange(false) || !RiotMissionActive(missions, count, savedStates)) {
    ResetRiotMissions(manager, missions, count, savedStates);
  } else {
    log::Info("[Misiones] Otro mundo de la misma ronda: conservo la misión de Chaos Squad en curso");
  }
  campaign_guard::Capture(manager);

  const std::vector<uint32_t> previous = PreviousMissions(manager);
  int forced = 0;
  for (int i = 0; i < count; ++i) {
    MissionEntry& mission = missions[i];
    const std::string name = MissionName(mission);
    if (IsRiotMission(name) || name.starts_with(kCollectiblePrefix)) {
      continue;
    }
    const bool active = savedStates[i] == kSavedActive;
    if (active) {
      log::Info("[Misiones] En curso en tu partida guardada: {}; cargo la ciudad como si estuviera completada", name);
    }
    // Una misión en curso siempre estorba. Las demás, según la lista del juego.
    if (active || previous.empty() || std::ranges::find(previous, mission.hash) != previous.end()) {
      mission.forceCompleted = 1;
      ++forced;
    }
  }
  log::Info("[Misiones] {} de {} misiones con la ciudad completada (la lista del juego trae {})", forced, count,
            previous.size());
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void BeginRound() { g_newRound = true; }

void WorldStartDetour(void* missionManager) {
  const int gameType = reinterpret_cast<int (*)()>(g_exeBase + kGetGameTypeRva)();
  campaign_guard::Release();  // Cada partida empieza sin foto.
  if (!chaos_session::Active() || gameType != kGameTypeChaosSquad) {
    g_originalWorldStart(missionManager);
    return;
  }
  ForceFinishedCity(missionManager);
  // No llamamos a la original: esa marcaría las misiones como completadas en
  // los datos que luego se guardan. Llamamos solo a la parte común.
  reinterpret_cast<void (*)(void*)>(g_exeBase + kLoadMissionZonesRva)(missionManager);
}

}  // namespace so::mission_world
