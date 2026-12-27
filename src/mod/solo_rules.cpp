#include "mod/solo_rules.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/net_info.hpp"
#include "mod/chaos_session.hpp"

#include <array>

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

bool PlayingAlone() {
  namespace net = game::net;
  const auto gameNet = memory::SafeRead<uintptr_t>(g_exeBase + net::kGameNetRva).value_or(0);
  const auto session = gameNet ? memory::SafeRead<uintptr_t>(gameNet + net::kGameNetSessionOffset).value_or(0) : 0;
  return !session || memory::SafeRead<uint32_t>(session + net::kSessionPeerCountOffset).value_or(0) == 0;
}

void SendSignalDetour(uint32_t name, bool overNetwork, const char* text) {
  if (chaos_session::Active()) {
    if (name == kTeamWipe) {
      if (PlayingAlone()) {
        log::Info("[Reglas] Moriste jugando solo: la misión sigue");
        return;
      }
      log::Info("[Reglas] Cayó todo el equipo: la misión fracasa");
    } else if (name == kEnableEncounters) {
      log::Info("[Reglas] El juego activa los enemigos de la ciudad");
    } else if (name == kDisableEncounters) {
      log::Info("[Reglas] El juego quita los enemigos de la ciudad (los de la misión siguen)");
    }
  }
  g_originalSendSignal(name, overNetwork, text);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Reglas", "señales de las misiones", g_exeBase + kSendSignalRva, kSendSignalExpected,
                             &SendSignalDetour, &g_originalSendSignal);
  }
}

}  // namespace so::solo_rules
