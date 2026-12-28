#include "game/riot_menu_patch.hpp"

#include <array>

namespace so::game::riot_menu_patch {
namespace {

// "Si la tecla es Keyboard.ESCAPE, es el caso N" en InputHandler.OnKeyDown y OnKeyUp.
// Solo se distinguen en qué variable guarda la tecla cada función.
constexpr uint8_t kMenuButtonCase = 11;
constexpr uint8_t kCloseButtonCase = 2;  // El mismo caso que la tecla Retroceso.

constexpr std::array<uint8_t, 14> EscapeCheck(uint8_t keyVariable, uint8_t buttonCase) {
  return {0x60, 0xC8, 0x08, 0x66, 0xD0, 0x08, 0x62, keyVariable, 0x1A, 0x06, 0x00, 0x00, 0x24, buttonCase};
}

bool Remap(flash::Bytes& menu, uint8_t keyVariable) {
  return flash::ReplaceBytes(menu, EscapeCheck(keyVariable, kMenuButtonCase), EscapeCheck(keyVariable, kCloseButtonCase));
}

}  // namespace

bool CloseWithEscape(flash::Bytes& menu) {
  constexpr uint8_t kKeyDownVariable = 5;
  constexpr uint8_t kKeyUpVariable = 4;
  return Remap(menu, kKeyDownVariable) && Remap(menu, kKeyUpVariable);
}

}  // namespace so::game::riot_menu_patch
