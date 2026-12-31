#include "mod/lobby_keys.hpp"

#include "core/log.hpp"

#include <windows.h>

#include <array>
#include <cstddef>

namespace so::lobby_keys {
namespace {

// La película de Flash con todos los menús, y su función HandleEvent(película, evento).
constexpr uintptr_t kGetMenusRva = 0x1947B80;
constexpr size_t kHandleEventSlot = 0x118 / sizeof(void*);
constexpr uintptr_t kMainControllerRva = 0x427B460;

// Lo que explica que un menú no responda: cuántos menús piden teclas, si algo las bloquea y
// el contexto de arriba de la pila (la sala usa el 5). Solo para el registro.
constexpr uintptr_t kMenusListeningRva = 0x433AA80;
constexpr uintptr_t kKeysBlockedRva = 0x433AA84;
constexpr uintptr_t kInputContextsRva = 0x31F4CC0;

struct KeyEvent {
  static constexpr uint32_t kDown = 5;
  static constexpr uint32_t kUp = 6;

  uint32_t type;
  uint32_t modifiers = 0;
  uint32_t code;
  uint32_t ascii = 0;
  uint32_t character = 0;
  uint8_t controller;
  uint8_t padding[3] = {};
};
static_assert(offsetof(KeyEvent, code) == 0x08 && offsetof(KeyEvent, controller) == 0x14);

struct Key {
  int key;
  const char* name;
  uint32_t menuCode = 0;  // Lo que manda el control. 0: el juego ya la traduce, solo la anotamos.
};
constexpr uint32_t kButtonX = 9;
constexpr uint32_t kButtonY = 32;
constexpr std::array kKeys{
    Key{'X', "X", kButtonX},   Key{'L', "L", kButtonY},
    Key{'W', "W"},             Key{'A', "A"},
    Key{'S', "S"},             Key{'D', "D"},
    Key{VK_UP, "arriba"},      Key{VK_DOWN, "abajo"},
    Key{VK_LEFT, "izquierda"}, Key{VK_RIGHT, "derecha"},
    Key{VK_RETURN, "Enter"},   Key{VK_SPACE, "Espacio"},
    Key{VK_BACK, "Retroceso"}, Key{VK_ESCAPE, "Esc"},
};

uintptr_t g_base = 0;
bool g_wasActive = false;
std::array<bool, kKeys.size()> g_down{};

template <class T>
const T& Global(uintptr_t rva) {
  return *reinterpret_cast<const T*>(g_base + rva);
}

bool GameHasFocus() {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  return process == GetCurrentProcessId();
}

void Send(uint32_t code, bool down) {
  void* menus = reinterpret_cast<void* (*)()>(g_base + kGetMenusRva)();
  if (!menus) {
    return;
  }
  const KeyEvent event{.type = down ? KeyEvent::kDown : KeyEvent::kUp,
                       .code = code,
                       .controller = Global<uint8_t>(kMainControllerRva)};
  const auto handle = (*static_cast<void* const* const*>(menus))[kHandleEventSlot];
  reinterpret_cast<uint32_t (*)(void*, const KeyEvent&)>(handle)(menus, event);
}

void LogPress(const Key& key) {
  const auto* contexts = &Global<int32_t>(kInputContextsRva);
  const int32_t top = contexts[4];
  log::Info("[Sala] Tecla {} (menús {}, bloqueos {}, contexto {})", key.name, Global<int32_t>(kMenusListeningRva),
            Global<int32_t>(kKeysBlockedRva), top >= 0 && top < 9 ? contexts[5 + top] : -1);
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Update(bool lobbyActive) {
  const bool wasActive = g_wasActive;
  g_wasActive = lobbyActive;
  if (!lobbyActive) {
    return;
  }
  const bool focused = GameHasFocus();
  for (size_t i = 0; i < kKeys.size(); ++i) {
    const bool down = focused && (GetAsyncKeyState(kKeys[i].key) & 0x8000);
    if (down == g_down[i]) {
      continue;
    }
    g_down[i] = down;
    if (!wasActive) {
      continue;  // Venía pulsada (o suelta) de antes de abrir la sala.
    }
    if (down) {
      LogPress(kKeys[i]);
    }
    if (kKeys[i].menuCode != 0) {
      Send(kKeys[i].menuCode, down);
    }
  }
}

}  // namespace so::lobby_keys
