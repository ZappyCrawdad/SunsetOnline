#pragma once

// Cambio en la tabla de puntuación de Pelotón Caos (riotobjectivecompletemenu.gfx).
//
// En los menús que se adaptaron a PC, Esc es "cerrar" (el botón B del control).
// A esta tabla nadie la adaptó: ahí Esc es el botón Menú, que no hace nada.

#include "game/flash_file.hpp"

namespace so::game::riot_menu_patch {

bool CloseWithEscape(flash::Bytes& menu);

}  // namespace so::game::riot_menu_patch
