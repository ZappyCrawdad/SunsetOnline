#include "mod/fall_rescue.hpp"

#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/fall_check.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"
#include "mod/player_guard.hpp"

#include <chrono>
#include <cstring>

namespace so::fall_rescue {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using player_guard::Matrix;

constexpr auto kSampleInterval = 500ms;
constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;
constexpr uint8_t kWarpWithLoadingScreen = 0x80;  // Espera a que cargue el destino.
constexpr float kArrivalHeight = 0.5F;

uintptr_t g_base = 0;
FallCheck g_check;
Clock::time_point g_nextSample{};

void ReturnTo(const FallCheck::Place& place, const FallCheck::Place& from) {
  auto* hero = static_cast<game::actors::Actor*>(game::players::ActorOf(g_base, game::players::LocalHandle(g_base)));
  void* processor = hero && hero->model ? game::FindComponent(g_base, hero, kWarpProcessorTypeRva) : nullptr;
  if (!processor) {
    return;
  }
  log::Info("[Caída] Atravesé el suelo en ({:.0f}, {:.0f}, {:.0f}); vuelvo a ({:.0f}, {:.0f}, {:.0f})", from[0], from[1], from[2],
            place[0], place[1], place[2]);
  alignas(16) Matrix where;
  std::memcpy(where.data(), hero->model, sizeof(where));  // Conserva hacia dónde mira.
  where[12] = place[0];
  where[13] = place[1] + kArrivalHeight;
  where[14] = place[2];
  reinterpret_cast<void (*)(void*, const Matrix*, uint8_t, void*, uint32_t)>(g_base + player_guard::kWarpRva)(
      processor, &where, kWarpWithLoadingScreen, nullptr, 0);
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextSample) {
    return;
  }
  g_nextSample = now + kSampleInterval;
  const bool story = game::session::InGame(g_base) && !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base);
  const auto me = story ? guest_world::MyPosition() : std::nullopt;
  if (!me) {
    g_check.Reset();
    return;
  }
  const auto step = g_check.Sample(*me);
  if (step.jumped) {
    log::Info("[Jugador] Salto de ({:.0f}, {:.0f}, {:.0f}) a ({:.0f}, {:.0f}, {:.0f})", step.from[0], step.from[1], step.from[2],
              (*me)[0], (*me)[1], (*me)[2]);
  }
  if (step.returnTo) {
    ReturnTo(*step.returnTo, *me);
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::fall_rescue
