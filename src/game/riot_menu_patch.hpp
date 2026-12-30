#pragma once

// Cambios en las teclas de dos pantallas de Pelotón Caos.
//
// La tabla de puntuación (riotobjectivecompletemenu.gfx):
//
// En los menús que se adaptaron a PC, Esc es "cerrar" (el botón B del control).
// A esta tabla nadie la adaptó: ahí Esc es el botón Menú, que no hace nada.

#include "game/flash_file.hpp"

namespace so::game::riot_menu_patch {

bool CloseWithEscape(flash::Bytes& menu);

// Las teclas de la sala de Pelotón Caos (riotsquadmenu.gfx), que tampoco se adaptó a PC:
// WASD o flechas para moverse, Intro o Espacio para elegir, X para invitar, L para dejar
// el grupo y Esc para cerrar.
bool UseLobbyKeys(flash::Bytes& menu);

}  // namespace so::game::riot_menu_patch
