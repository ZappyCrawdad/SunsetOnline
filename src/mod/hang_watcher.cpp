#include "mod/hang_watcher.hpp"

#include "core/crash.hpp"
#include "core/log.hpp"

#include <windows.h>


namespace so {
namespace {

// Cuánto tiempo debe estar la ventana "No responde" antes del informe.
constexpr int kHungThresholdMs = 8'000;

// Ventana principal (visible y sin dueño) de este proceso.
HWND FindGameWindow() {
  struct Search {
    DWORD pid;
    HWND found;
  } search{GetCurrentProcessId(), nullptr};
  EnumWindows(
      [](HWND window, LPARAM param) -> BOOL {
        auto* s = reinterpret_cast<Search*>(param);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid == s->pid && IsWindowVisible(window) && GetWindow(window, GW_OWNER) == nullptr) {
          s->found = window;
          return FALSE;  // Encontrada: dejamos de buscar.
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

}  // namespace

HangWatcher::HangWatcher(const memory::Module& exe, int tickMs, const std::atomic<uint32_t>* heartbeat)
    : exe_(exe), tickMs_(tickMs), heartbeat_(heartbeat) {}

void HangWatcher::Tick() {
  // 1) A mano: Ctrl + F12.
  const bool keyDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F12) & 0x8000);
  if (keyDown && !keyWasDown_) {
    log::Info("[congelamiento] Informe pedido con Ctrl + F12");
    crash::ReportAllThreads(!dumpWritten_);
    dumpWritten_ = true;
  }
  keyWasDown_ = keyDown;

  // 2) ¿Se atascó el bucle principal del mod?
  if (const uint32_t beat = heartbeat_->load(); beat != lastHeartbeat_) {
    lastHeartbeat_ = beat;
    msWithoutHeartbeat_ = 0;
    loopStuckReported_ = false;
  } else if ((msWithoutHeartbeat_ += tickMs_) >= kHungThresholdMs && !loopStuckReported_) {
    log::Info("[congelamiento] El bucle principal del mod no avanza desde hace {} s", msWithoutHeartbeat_ / 1000);
    crash::ReportAllThreads(false);
    loopStuckReported_ = true;
  }

  // 3) Ventana "No responde".
  const HWND window = FindGameWindow();
  if (window && IsHungAppWindow(window)) {
    msHung_ += tickMs_;
    if (!hungReported_ && msHung_ >= kHungThresholdMs) {
      log::Info("[congelamiento] La ventana del juego no responde desde hace {} s", msHung_ / 1000);
      crash::ReportAllThreads(!dumpWritten_);
      dumpWritten_ = true;
      hungReported_ = true;
    }
  } else {
    if (hungReported_) {
      log::Info("[congelamiento] La ventana volvió a responder");
    }
    msHung_ = 0;
    hungReported_ = false;
  }
}

}  // namespace so
