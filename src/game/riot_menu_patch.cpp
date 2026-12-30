#include "game/riot_menu_patch.hpp"

#include <array>
#include <span>
#include <utility>

namespace so::game::riot_menu_patch {
namespace {

// "Si la tecla es Keyboard.X, es el caso N" en InputHandler.OnKeyDown y OnKeyUp. Entre las
// dos funciones solo cambia en qué variable guardan la tecla. `keyboard` y `key` son los
// números que cada archivo les da a la clase Keyboard y a la tecla.
using Name = std::array<uint8_t, 2>;
constexpr std::array<uint8_t, 14> KeyCheck(Name keyboard, Name key, uint8_t keyVariable, uint8_t buttonCase) {
  return {0x60, keyboard[0], keyboard[1], 0x66, key[0], key[1], 0x62, keyVariable, 0x1A, 0x06, 0x00, 0x00, 0x24, buttonCase};
}

struct Remap {
  Name key;
  uint8_t from;
  uint8_t to;
};

// Los casos: qué botón del control es cada tecla.
constexpr uint8_t kButtonA = 1;
constexpr uint8_t kButtonB = 2;  // El de la tecla Retroceso.
constexpr uint8_t kRight = 3;
constexpr uint8_t kLeft = 5;
constexpr uint8_t kUp = 7;
constexpr uint8_t kDown = 9;
constexpr uint8_t kButtonX = 12;
constexpr uint8_t kButtonY = 13;

bool Apply(flash::Bytes& menu, Name keyboard, std::span<const Remap> remaps) {
  constexpr std::array<uint8_t, 2> kKeyVariables{5, 4};  // Al pulsar y al soltar.
  flash::Bytes patched = menu;
  for (const uint8_t variable : kKeyVariables) {
    for (const Remap& remap : remaps) {
      if (!flash::ReplaceBytes(patched, KeyCheck(keyboard, remap.key, variable, remap.from),
                               KeyCheck(keyboard, remap.key, variable, remap.to))) {
        return false;
      }
    }
  }
  menu = std::move(patched);
  return true;
}

}  // namespace

bool CloseWithEscape(flash::Bytes& menu) {
  constexpr std::array kRemaps{Remap{{0xD0, 0x08}, 11, kButtonB}};
  return Apply(menu, {0xC8, 0x08}, kRemaps);
}

bool UseLobbyKeys(flash::Bytes& menu) {
  constexpr std::array kRemaps{
      Remap{{0x8F, 0x0A}, 8, kUp},         // W. De fábrica, WASD es la palanca derecha.
      Remap{{0x90, 0x0A}, 10, kDown},      // S
      Remap{{0x8E, 0x0A}, 6, kLeft},       // A
      Remap{{0x8D, 0x0A}, 4, kRight},      // D
      Remap{{0x91, 0x0A}, 11, kButtonB},   // Esc
      Remap{{0x93, 0x0A}, 13, kButtonA},   // Espacio
      Remap{{0x94, 0x0A}, 14, kButtonY},   // L
      Remap{{0x98, 0x0A}, 18, kButtonX},   // X
  };
  return Apply(menu, {0x89, 0x0A}, kRemaps);
}

}  // namespace so::game::riot_menu_patch
