#pragma once

// El cambio en el menú principal (title.gfx): agrega opciones a la lista que
// sale cuando hay partidas guardadas.

#include "game/flash_file.hpp"

#include <span>
#include <string_view>

namespace so::game::title_menu_patch {

// Una opción nueva: la clave de su texto y el comando que manda al elegirla.
struct Option {
  std::string_view textKey;
  std::string_view command;
};

// Pone `options` debajo de "Continuar". Devuelve false, sin tocar `menu`, si no
// es el menú que conocemos.
bool AddOptions(flash::Bytes& menu, std::span<const Option> options);

}  // namespace so::game::title_menu_patch
