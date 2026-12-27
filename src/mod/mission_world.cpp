#include "mod/mission_world.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"

#include <algorithm>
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

constexpr int kSavedActive = 1;
constexpr std::string_view kRiotPrefix = "RS_";  // Los guiones de Chaos Squad empiezan así.

uintptr_t g_exeBase = 0;
bool g_enabled = false;
void* g_riotConfig = nullptr;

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

// Las misiones que el propio juego daría por completadas; vacío si no puede saberlo.
std::vector<uint32_t> PreviousMissions(void* manager) {
  void* order = static_cast<uint8_t*>(manager) + kMissionOrderOffset;
  const int known = Field<int>(order, kMissionOrderCountOffset);
  log::Info("[Misiones] Orden de misiones: {} relaciones cargadas | configuración de Chaos Squad: {}", known,
            g_riotConfig ? "sí" : "no");
  if (known <= 0 || !g_riotConfig) {
    return {};
  }
  std::vector<uint32_t> hashes(kMaxPreviousMissions);
  const auto getPrevious = reinterpret_cast<int (*)(void*, uint32_t, uint32_t*, int)>(g_exeBase + kGetPreviousMissionsRva);
  const int count = getPrevious(order, Field<uint32_t>(g_riotConfig, kConfigUnlockMissionOffset), hashes.data(), kMaxPreviousMissions);
  hashes.resize(std::clamp(count, 0, kMaxPreviousMissions));
  return hashes;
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

  const std::vector<uint32_t> previous = PreviousMissions(manager);
  int forced = 0;
  for (int i = 0; i < count; ++i) {
    MissionEntry& mission = missions[i];
    const std::string name = MissionName(mission);
    if (name.starts_with(kRiotPrefix)) {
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

void Init(uintptr_t exeBase, bool enabled) {
  g_exeBase = exeBase;
  g_enabled = enabled;
}

void SetRiotConfig(void* config) { g_riotConfig = config; }

void WorldStartDetour(void* missionManager) {
  const int gameType = reinterpret_cast<int (*)()>(g_exeBase + kGetGameTypeRva)();
  if (!g_enabled || gameType != kGameTypeChaosSquad) {
    g_originalWorldStart(missionManager);
    return;
  }
  ForceFinishedCity(missionManager);
  // No llamamos a la original: esa marcaría las misiones como completadas en
  // los datos que luego se guardan. Llamamos solo a la parte común.
  reinterpret_cast<void (*)(void*)>(g_exeBase + kLoadMissionZonesRva)(missionManager);
}

}  // namespace so::mission_world
