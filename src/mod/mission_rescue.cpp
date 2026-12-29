#include "mod/mission_rescue.hpp"

#include "core/log.hpp"
#include "game/session.hpp"

#include <windows.h>

#include <chrono>
#include <optional>

namespace so::mission_rescue {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kHoldTime = std::chrono::seconds(2);  // Para que no pase por accidente.

constexpr uintptr_t kMissionManagerPtrRva = 0x41FB948;
constexpr uintptr_t kMissionStatusRva = 0x1241170;  // (gestor, guion): 0 sin empezar, 1 en curso, 2 completada.
constexpr int kInProgress = 1;

// FailMission(gestor, guion, qué hacer después, motivo, texto)
constexpr uintptr_t kFailMissionRva = 0x123FF60;
constexpr int kRemoveFromMissionList = 2;  // Lo que piden las misiones de Chaos Squad al fallar.
constexpr uint32_t kNoReason = 0x0A8BDE3E;

uintptr_t g_base = 0;
std::optional<Clock::time_point> g_heldSince;
bool g_done = false;  // Ya se hizo con esta pulsación; hay que soltar las teclas.

bool KeysDown() { return (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F8) & 0x8000); }

bool HeldLongEnough() {
  if (!KeysDown()) {
    g_heldSince.reset();
    g_done = false;
    return false;
  }
  const auto now = Clock::now();
  if (!g_heldSince) {
    g_heldSince = now;
  }
  if (g_done || now - *g_heldSince < kHoldTime) {
    return false;
  }
  g_done = true;
  return true;
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Update(const char* script) {
  if (!HeldLongEnough()) {
    return;
  }
  if (!game::session::IsHost(g_base)) {
    log::Info("[Rescate] Ctrl + F8: solo el anfitrión puede dar una misión por fallida");
    return;
  }
  void* manager = *reinterpret_cast<void**>(g_base + kMissionManagerPtrRva);
  if (!manager || !script ||
      reinterpret_cast<int (*)(void*, const char*)>(g_base + kMissionStatusRva)(manager, script) != kInProgress) {
    log::Info("[Rescate] Ctrl + F8: no hay una misión de Chaos Squad en curso");
    return;
  }
  log::Info("[Rescate] Doy por fallida la misión {} para que la ronda siga", script);
  reinterpret_cast<void (*)(void*, const char*, int, uint32_t, const char*)>(g_base + kFailMissionRva)(
      manager, script, kRemoveFromMissionList, kNoReason, nullptr);
}

}  // namespace so::mission_rescue
