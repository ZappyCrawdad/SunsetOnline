#pragma once

// Cerrar la sala de Pelotón Caos no es salir del grupo, y aceptar una invitación no saca a nadie
// de su partida: cada quien sigue jugando mientras espera.
//
// Mientras tanto, un letrero pequeño aparece y desaparece abajo a la derecha. Es el que el juego
// original usaba al buscar partida. Cuando el anfitrión empieza, quien esperaba entra solo.

#include <cstdint>

namespace so::group_wait {

void Init(uintptr_t exeBase);
void Tick();

bool Waiting();  // ¿Esta PC juega por su cuenta mientras su grupo espera?

}  // namespace so::group_wait
