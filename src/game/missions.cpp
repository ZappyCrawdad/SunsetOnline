#include "game/missions.hpp"

#include <cstddef>
#include <vector>

namespace so::game::missions {
namespace {

constexpr uintptr_t kManagerRva = 0x41FB948;  // Puntero al gestor de misiones.
constexpr size_t kMissionsOffset = 0x20;      // Lista de misiones...
constexpr size_t kMissionCountOffset = 0x28;  // ...y cuántas hay.
constexpr size_t kMissionStride = 0x30;       // Lo que ocupa cada misión en la lista.
constexpr size_t kMissionAssetNameOffset = 0x18;
constexpr size_t kOwnStatesOffset = 0x58;     // Los estados de tu partida guardada.
constexpr size_t kCurrentStatesOffset = 0x4D698;  // Puntero a los estados en uso.
constexpr int32_t kMaxMissions = 1024;

std::string ReadName(uintptr_t mission) {
  const auto asset = memory::SafeRead<uintptr_t>(mission).value_or(0);
  const auto text = asset ? memory::SafeRead<uintptr_t>(asset + kMissionAssetNameOffset).value_or(0) : 0;
  char buffer[64] = {};
  if (!text || !memory::SafeCopy(text, buffer, sizeof(buffer) - 1)) {
    return "(sin nombre)";
  }
  return buffer;
}

}  // namespace

Snapshot Read(const memory::Module& exe) {
  const auto manager = memory::SafeRead<uintptr_t>(exe.base + kManagerRva).value_or(0);
  if (!manager) {
    return {};
  }
  const auto list = memory::SafeRead<uintptr_t>(manager + kMissionsOffset).value_or(0);
  const auto count = memory::SafeRead<int32_t>(manager + kMissionCountOffset).value_or(0);
  const auto current = memory::SafeRead<uintptr_t>(manager + kCurrentStatesOffset).value_or(0);
  const auto states = current ? memory::SafeRead<uintptr_t>(current).value_or(0) : 0;
  if (!list || !states || count <= 0 || count > kMaxMissions) {
    return {};
  }
  std::vector<State> values(static_cast<size_t>(count));
  if (!memory::SafeCopy(states, values.data(), values.size() * sizeof(State))) {
    return {};
  }
  Snapshot snapshot;
  snapshot.usingOwnStates = current == manager + kOwnStatesOffset;
  snapshot.missions.reserve(values.size());
  for (size_t i = 0; i < values.size(); ++i) {
    snapshot.missions.push_back({ReadName(list + i * kMissionStride), values[i]});
  }
  return snapshot;
}

bool IsCollectible(const Mission& mission) { return mission.name.starts_with("COLL_"); }

}  // namespace so::game::missions
