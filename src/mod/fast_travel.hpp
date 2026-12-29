#pragma once

// Viaje rápido por separado cuando hay más de un jugador.
//
// El juego hace el viaje rápido volviendo a cargar la ciudad, y en una partida
// en red eso se lleva a todos. Aquí movemos solo al personaje de quien lo pidió,
// con el teletransporte del propio juego (el que usan los guiones), que enseña
// la pantalla de carga solo en esa PC. En solitario no cambia nada.

#include "core/memory.hpp"

namespace so::fast_travel {

void Init(const memory::Module& exe);

// Instala el desvío cuando el código del juego está listo.
void Tick();

}  // namespace so::fast_travel
