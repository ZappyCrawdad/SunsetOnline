#include "mod/world_reload.hpp"

#include "core/log.hpp"
#include "core/screen_light.hpp"
#include "game/game_info.hpp"
#include "game/loading_screen.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <optional>

namespace so::world_reload {
namespace {

constexpr uintptr_t kFadeStepRva = 0x4368D60 + 0xD0;  // El fundido: 0 = se ve la ciudad, 9 = negro.
constexpr uintptr_t kWorldRva = 0x3ADEF80;
constexpr uintptr_t kWorldStepRva = kWorldRva + 0x1833C;   // En qué paso va la carga de la ciudad.
constexpr uintptr_t kHideCountdownRva = kWorldRva + 0x18374;  // Fotogramas que faltan para quitar el telón.

// El telón: una capa negra del HUD. Quitarlo cuando no está no hace nada.
constexpr uintptr_t kGetHudRva = 0x52B7D0;
constexpr uintptr_t kHideCurtainRva = 0x52F940;  // (HUD, segundos, retraso)
constexpr float kHideSeconds = 0.3f;

// Ventanas que, al abrirse, se quedan con el telón. Cada una tiene una marca de "voy a abrirme".
struct Window {
  uintptr_t screen;
  size_t pendingOffset;
};
constexpr std::array<Window, 4> kWindows{{
    {0x3C19830, 0xCC},   // Empezar una misión.
    {0x3C19940, 0x2D3},  // Misión terminada.
    {0x3C44DC0, 0x15D},  // Ropa.
    {0x3C1BF00, 0x113},  // Menú principal.
}};
constexpr size_t kScreenStateOffset = 0x74;
constexpr int32_t kScreenClosed = 1;

using Clock = std::chrono::steady_clock;
constexpr auto kWatchFor = std::chrono::seconds(20);
// Cuándo quitar el telón, contando desde que se vuelve a jugar. Varias veces, por si algo lo vuelve a poner.
constexpr std::array kHideAt{std::chrono::milliseconds(300), std::chrono::milliseconds(1000), std::chrono::milliseconds(2500)};
constexpr int kBlackBelow = 6;  // De 0 a 255.

struct Snapshot {
  int loadingScreen;
  int worldStep;
  int fadeStep;
  int pendingWindows;  // Un bit por cada una de kWindows.
  bool operator==(const Snapshot&) const = default;
};

uintptr_t g_base = 0;

// Solo en el hilo del juego.
bool g_wasPlaying = false;
std::optional<Clock::time_point> g_reloadStart;
std::optional<Clock::time_point> g_playingSince;
size_t g_hidesDone = 0;
Snapshot g_last{};

// El hilo de Tick mira la pantalla mientras esto sea true.
std::atomic<bool> g_watchScreen{false};

template <class T>
T Read(uintptr_t rva) {
  return *reinterpret_cast<const T*>(g_base + rva);
}

int PendingWindows() {
  int bits = 0;
  for (size_t i = 0; i < kWindows.size(); ++i) {
    bits |= (Read<uint8_t>(kWindows[i].screen + kWindows[i].pendingOffset) != 0) << i;
  }
  return bits;
}

bool AnyWindowOpen() {
  for (const Window& window : kWindows) {
    if (Read<int32_t>(window.screen + kScreenStateOffset) > kScreenClosed) {
      return true;
    }
  }
  return false;
}

void HideCurtain() {
  if (void* hud = reinterpret_cast<void* (*)(int)>(g_base + kGetHudRva)(0)) {
    log::Info("[Recarga] Ya se puede jugar; quito el telón negro (ventanas por abrirse: {})", PendingWindows());
    reinterpret_cast<void (*)(void*, float, float)>(g_base + kHideCurtainRva)(hud, kHideSeconds, 0.0f);
  }
}

void HideCurtainOnTime(Clock::time_point now) {
  if (!g_playingSince || g_hidesDone == kHideAt.size() || now - *g_playingSince < kHideAt[g_hidesDone]) {
    return;
  }
  ++g_hidesDone;
  if (Read<int32_t>(kHideCountdownRva) == 0 && !AnyWindowOpen() && !game::session::PlayingAlone(g_base) &&
      !game::session::IsChaosSquad(g_base)) {
    HideCurtain();
  }
}

void LogSteps(Clock::duration elapsed) {
  const Snapshot now{game::loading_screen::Requests(g_base), Read<int32_t>(kWorldStepRva), Read<int32_t>(kFadeStepRva),
                     PendingWindows()};
  if (now != g_last) {
    log::Info("[Recarga] {:.2f} s: pantalla de carga {}, paso de la ciudad {}, fundido {}, ventanas por abrirse {}",
              std::chrono::duration<double>(elapsed).count(), now.loadingScreen, now.worldStep, now.fadeStep, now.pendingWindows);
    g_last = now;
  }
}

void OnFrame() {
  const memory::Module exe{g_base};
  const auto now = Clock::now();
  const bool playing = game::IsCurrentMode(exe, game::GameMode::Gameplay);
  if (g_wasPlaying && game::IsCurrentMode(exe, game::GameMode::Loading)) {
    g_reloadStart = now;
    g_playingSince.reset();
    g_hidesDone = 0;
    g_last = {-1, -1, -1, -1};
    g_watchScreen = true;
  }
  g_wasPlaying = playing;
  if (!g_reloadStart) {
    return;
  }
  if (playing && !g_playingSince) {
    g_playingSince = now;
  }
  LogSteps(now - *g_reloadStart);
  if (playing) {
    HideCurtainOnTime(now);
  }
  if (now - *g_reloadStart > kWatchFor) {
    g_reloadStart.reset();
    g_watchScreen = false;
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  static std::optional<bool> wasBlack;
  if (!g_watchScreen) {
    wasBlack.reset();
    return;
  }
  const auto light = screen_light::Average();
  if (light && wasBlack != (*light < kBlackBelow)) {
    wasBlack = *light < kBlackBelow;
    log::Info("[Recarga] La pantalla se ve {} (brillo {} de 255)", *wasBlack ? "negra" : "normal", *light);
  }
}

}  // namespace so::world_reload
