#pragma once

// Cambiar entre la campaña y Pelotón Caos desde la pausa.
//
// El juego solo sabe empezar una partida desde el menú principal. Pasamos por
// ahí igual (así los demás jugadores siguen conectados), pero con la pantalla
// de carga puesta: el jugador ve una sola carga y entra directo.

#include "mod/chaos_session.hpp"

#include <cstdint>

namespace so::mode_switch {

void Init(uintptr_t exeBase);  // Llamar antes del primer Tick de frame_events.
void Tick();

// "Continuar" desde el menú: actualiza cuál es la última partida y vigila que se lea bien, para
// que el juego nunca empiece una desde cero por error. false: aún guarda, hay que esperar.
bool PrepareContinue();

// exitToMenu: lo que hace salir al menú principal. En el hilo del juego.
void Begin(chaos_session::Mode mode, void (*exitToMenu)());

}  // namespace so::mode_switch
