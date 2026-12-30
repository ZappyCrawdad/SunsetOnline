#pragma once

// Dónde está cada jugador, en los dos mapas del juego.
//
//   - Minimapa: el juego ya dibuja a los demás con un punto, pero lo quita a más de
//     107 metros. Ahora se queda en el borde del círculo, señalando hacia dónde están.
//   - Mapa de la pausa: el juego solo coloca la flecha de esta PC. Agregamos una de
//     otro color por cada jugador, y todas se mueven mientras el mapa está abierto.

#include <cstdint>

namespace so::player_map {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::player_map
