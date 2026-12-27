#include "mod/chaos_session.hpp"

#include <atomic>

namespace so::chaos_session {
namespace {

std::atomic<bool> g_enabled{false};
std::atomic<bool> g_requested{false};
std::atomic<bool> g_active{false};

}  // namespace

void Init(bool enabled) { g_enabled = enabled; }
bool Enabled() { return g_enabled; }

void Request() { g_requested = true; }
void CancelRequest() { g_requested = false; }
bool TakeRequest() { return g_requested.exchange(false); }

void SetActive(bool active) { g_active = active; }
bool Active() { return g_active; }

}  // namespace so::chaos_session
