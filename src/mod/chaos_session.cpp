#include "mod/chaos_session.hpp"

#include <atomic>

namespace so::chaos_session {
namespace {

std::atomic<bool> g_enabled{false};
std::atomic<bool> g_requested{false};
std::atomic<bool> g_active{false};
std::atomic<Mode> g_switch{Mode::None};

}  // namespace

void Init(bool enabled) { g_enabled = enabled; }
bool Enabled() { return g_enabled; }

void Request() { g_requested = true; }
void CancelRequest() { g_requested = false; }
bool TakeRequest() { return g_requested.exchange(false); }

void SetActive(bool active) { g_active = active; }
bool Active() { return g_active; }

void RequestSwitch(Mode mode) { g_switch = mode; }
bool SwitchPending() { return g_switch != Mode::None; }
bool Starting() { return g_requested || g_switch == Mode::ChaosSquad; }
Mode TakeSwitch() { return g_switch.exchange(Mode::None); }

}  // namespace so::chaos_session
