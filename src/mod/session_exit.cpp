#include "mod/session_exit.hpp"

#include "core/log.hpp"

#include <windows.h>
#include <xinput.h>

namespace so::session_exit {
namespace {

// GameManager::EndLevelToMainMenu(director). Solo hace algo en el anfitrión.
constexpr uintptr_t kEndToMainMenuRva = 0x561E10;
constexpr size_t kHasAuthoritySlot = 6;  // Función virtual: true en el anfitrión.
constexpr ULONGLONG kHoldMilliseconds = 1500;
constexpr WORD kPadCombo = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START;

uintptr_t g_exeBase = 0;
bool g_enabled = false;
ULONGLONG g_heldSince = 0;  // 0 = no está pulsado.
bool g_requested = false;   // Para pedirlo una sola vez por pulsación.

using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

// La misma XInput que ya cargó el juego.
GetStateFn FindGetState() {
  HMODULE module = GetModuleHandleW(L"XInput9_1_0.dll");
  return module ? reinterpret_cast<GetStateFn>(reinterpret_cast<void*>(GetProcAddress(module, "XInputGetState"))) : nullptr;
}

bool GameHasFocus() {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  return process == GetCurrentProcessId();
}

// Solo miramos el primer mando: preguntar por mandos que no existen es lento.
bool PadComboDown() {
  static const GetStateFn getState = FindGetState();
  XINPUT_STATE state{};
  return getState && getState(0, &state) == ERROR_SUCCESS && (state.Gamepad.wButtons & kPadCombo) == kPadCombo;
}

bool KeyboardComboDown() { return (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F10) & 0x8000); }

}  // namespace

void Init(uintptr_t exeBase, bool enabled) {
  g_exeBase = exeBase;
  g_enabled = enabled;
}

void Update(void* gameManager) {
  if (!g_enabled) {
    return;
  }
  if (!GameHasFocus() || (!KeyboardComboDown() && !PadComboDown())) {
    g_heldSince = 0;
    g_requested = false;
    return;
  }
  const ULONGLONG now = GetTickCount64();
  if (g_heldSince == 0) {
    g_heldSince = now;
  }
  if (g_requested || now - g_heldSince < kHoldMilliseconds) {
    return;
  }
  g_requested = true;
  auto** functions = *static_cast<void***>(gameManager);
  if (!reinterpret_cast<bool (*)(void*)>(functions[kHasAuthoritySlot])(gameManager)) {
    log::Info("[Salir] Solo el anfitrión puede terminar la partida desde aquí");
    return;
  }
  log::Info("[Salir] Termino Chaos Squad y vuelvo al menú principal");
  reinterpret_cast<void (*)(void*)>(g_exeBase + kEndToMainMenuRva)(gameManager);
}

}  // namespace so::session_exit
