#pragma once

// Hace que "Salir al menú principal" funcione para los invitados.
//
// En la pausa, el juego de PC solo cierra la partida si esta PC es la
// anfitriona. Si eres invitado no hace nada, porque el multijugador se quitó.
// Aquí el invitado abandona la sesión con la función del propio juego. Al
// quedarse sin sesión, el juego descarga la ciudad y vuelve solo al menú.
// La partida del anfitrión sigue en marcha.
//
// Si la partida era de Pelotón Caos, después se carga la campaña, como en el original.

#include <cstdint>

namespace so::guest_exit {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::guest_exit
