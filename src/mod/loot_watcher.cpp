#include "mod/loot_watcher.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <string>

namespace so::loot_watcher {
namespace {

using Clock = std::chrono::steady_clock;

// LootPlacementManager::OnLootPickedUp(gestor, evento). Solo cuenta en el anfitrión.
constexpr uintptr_t kPickedUpRva = 0x62AD10;
constexpr std::array<uint8_t, 10> kPickedUpExpected{
    0x48, 0x89, 0x5C, 0x24, 0x10,  // mov [rsp+0x10], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x50,        // sub rsp, 0x50
};
using PickedUpFn = void (*)(void* manager, const void* event);

struct PlayerScore {
  uint32_t player;
  float score;
};
constexpr size_t kSpawnedOffset = 0x2074;      // Cuántos objetos se repartieron.
constexpr size_t kTotalScoreOffset = 0x2078;   // Cuánto valen todos juntos.
constexpr size_t kPlayersOffset = 0x207C;      // PlayerScore[16]
constexpr size_t kPlayerCountOffset = 0x20FC;
constexpr size_t kTeamScoreOffset = 0x2100;
constexpr uint32_t kMaxPlayers = 16;

constexpr auto kLogInterval = std::chrono::seconds(2);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
PickedUpFn g_original = nullptr;
Clock::time_point g_lastLog{};  // Solo se usa en el hilo del juego.

template <class T>
const T& Field(const void* object, size_t offset) {
  return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

void PickedUpDetour(void* manager, const void* event) {
  g_original(manager, event);
  const auto now = Clock::now();
  if (now - g_lastLog < kLogInterval) {
    return;
  }
  g_lastLog = now;
  const float team = Field<float>(manager, kTeamScoreOffset);
  const float total = Field<float>(manager, kTotalScoreOffset);
  const auto* players = &Field<PlayerScore>(manager, kPlayersOffset);
  std::string detail;
  for (uint32_t i = 0; i < std::min(Field<uint32_t>(manager, kPlayerCountOffset), kMaxPlayers); ++i) {
    detail += std::format(" | jugador 0x{:X}: {:.0f}", players[i].player, players[i].score);
  }
  log::Info("[Recolectar] {:.0f} de {:.0f} puntos ({:.0f} %), {} objetos repartidos{}", team, total,
            total > 0.0f ? team / total * 100.0f : 0.0f, Field<uint32_t>(manager, kSpawnedOffset), detail);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Recolectar", "puntos recogidos", g_exeBase + kPickedUpRva, kPickedUpExpected,
                             &PickedUpDetour, &g_original);
  }
}

}  // namespace so::loot_watcher
