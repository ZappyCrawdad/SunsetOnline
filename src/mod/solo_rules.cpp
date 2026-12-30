#include "mod/solo_rules.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/mission_start_guard.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

namespace so::solo_rules {
namespace {

// Los guiones de las misiones se avisan entre ellos con señales que tienen
// nombre: SendSignal(hash del nombre, por red, texto).
constexpr uintptr_t kSendSignalRva = 0x187B820;
constexpr std::array<uint8_t, 17> kSendSignalExpected{
    0x40, 0x55,                                      // push rbp
    0x48, 0x81, 0xEC, 0x40, 0x01, 0x00, 0x00,        // sub rsp, 0x140
    0x4C, 0x89, 0xB4, 0x24, 0x30, 0x01, 0x00, 0x00,  // mov [rsp+0x130], r14
};
using SendSignalFn = void (*)(uint32_t name, bool overNetwork, const char* text);

constexpr uint32_t kTeamWipe = 0x475D6EFB;           // "TEAM WIPE FAILURE"
constexpr uint32_t kEnableEncounters = 0xE6136B1A;   // "Enable Encounters"
constexpr uint32_t kDisableEncounters = 0x379AD4C1;  // "Disable Encounters"

uintptr_t g_exeBase = 0;
bool g_hooked = false;
SendSignalFn g_originalSendSignal = nullptr;

// Los jugadores que ya entraron a la ciudad. Quien todavía carga no cuenta como caído,
// pero el juego sí lo contaba y la misión fracasaba al morir los demás. Solo en el hilo del juego.
constexpr auto kLookInterval = std::chrono::milliseconds(250);
std::vector<uint32_t> g_arrived;
std::chrono::steady_clock::time_point g_nextLook{};

void OnFrame() {
  const auto now = std::chrono::steady_clock::now();
  if (now < g_nextLook) {
    return;
  }
  g_nextLook = now + kLookInterval;
  std::vector<uint32_t> arrived;
  if (game::session::InGame(g_exeBase)) {
    game::players::ForEach(g_exeBase, [&](uint32_t player, const float* place) {
      if (place || std::ranges::find(g_arrived, player) != g_arrived.end()) {  // Al morir puede quedarse un momento sin personaje.
        arrived.push_back(player);
      }
    });
  }
  g_arrived = std::move(arrived);
}

void SendSignalDetour(uint32_t name, bool overNetwork, const char* text) {
  if (chaos_session::Active()) {
    if (name == kTeamWipe) {
      if (g_arrived.size() <= 1) {
        log::Info("[Reglas] Murió el único jugador que ya entró (de {}): la misión sigue", game::session::PlayerCount(g_exeBase));
        return;
      }
      log::Info("[Reglas] Cayó todo el equipo: la misión fracasa");
    } else if (name == kEnableEncounters) {
      log::Info("[Reglas] El juego activa los enemigos de la ciudad");
    } else if (name == kDisableEncounters) {
      log::Info("[Reglas] El juego quita los enemigos de la ciudad (los de la misión siguen)");
    }
  }
  mission_start_guard::OnSignal(name, overNetwork, text);
  g_originalSendSignal(name, overNetwork, text);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Reglas", "señales de las misiones", g_exeBase + kSendSignalRva, kSendSignalExpected,
                             &SendSignalDetour, &g_originalSendSignal);
  }
}

}  // namespace so::solo_rules
