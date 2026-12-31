#include "mod/world_reload.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/loading_screen.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>

namespace so::world_reload {
namespace {

// HeroStateCheckpointWarpLocal::OnEnter(estado, datos): el personaje de esta PC espera, en negro,
// a que la ciudad esté lista a su alrededor.
constexpr uintptr_t kEnterRva = 0x383F90;
constexpr std::array<uint8_t, 13> kEnterExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
    0x48, 0x8B, 0xDA,              // mov rbx, rdx
};
constexpr size_t kWaitForOthersOffset = 0x118;  // byte del estado: 1 = esperar también a los demás.
using EnterFn = void (*)(void* state, const void* data);

// Lo que se apunta en el registro.
constexpr uintptr_t kFadeStepRva = 0x4368D60 + 0xD0;   // El fundido: 0 = se ve la ciudad, 9 = negro.
constexpr uintptr_t kWorldStepRva = 0x3ADEF80 + 0x1833C;  // En qué paso va la carga de la ciudad.
constexpr auto kWatchFor = std::chrono::seconds(20);

using Clock = std::chrono::steady_clock;

struct Snapshot {
  int loadingScreen;
  int worldStep;
  int fadeStep;
  bool operator==(const Snapshot&) const = default;
};

uintptr_t g_base = 0;
bool g_enterHooked = false;
EnterFn g_enter = nullptr;

// Solo en el hilo del juego.
bool g_wasPlaying = false;
std::optional<Clock::time_point> g_reloadStart;
Snapshot g_last{};

int32_t ReadInt(uintptr_t rva) { return *reinterpret_cast<const int32_t*>(g_base + rva); }

void EnterDetour(void* state, const void* data) {
  g_enter(state, data);
  auto& waitForOthers = static_cast<uint8_t*>(state)[kWaitForOthersOffset];
  if (waitForOthers && !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base)) {
    log::Info("[Recarga] No espero a que terminen de cargar los demás jugadores");
    waitForOthers = 0;
  }
}

void OnFrame() {
  const memory::Module exe{g_base};
  if (g_wasPlaying && game::IsCurrentMode(exe, game::GameMode::Loading)) {
    g_reloadStart = Clock::now();
    g_last = {-1, -1, -1};
  }
  g_wasPlaying = game::IsCurrentMode(exe, game::GameMode::Gameplay);
  if (!g_reloadStart) {
    return;
  }
  const auto elapsed = Clock::now() - *g_reloadStart;
  const Snapshot now{game::loading_screen::Requests(g_base), ReadInt(kWorldStepRva), ReadInt(kFadeStepRva)};
  if (now != g_last) {
    log::Info("[Recarga] {:.2f} s: pantalla de carga {}, paso de la ciudad {}, fundido {}",
              std::chrono::duration<double>(elapsed).count(), now.loadingScreen, now.worldStep, now.fadeStep);
    g_last = now;
  }
  if (elapsed > kWatchFor) {
    g_reloadStart.reset();
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_enterHooked) {
    g_enterHooked = hook::Install("Recarga", "esperar en negro después de cargar", g_base + kEnterRva, kEnterExpected,
                                  &EnterDetour, &g_enter);
  }
}

}  // namespace so::world_reload
