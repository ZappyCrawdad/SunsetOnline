#pragma once

// La misión que hace otro jugador lejos de aquí no le quita la interfaz ni los controles al de esta PC.
//
// Los guiones de una misión ocultan la interfaz y bloquean al personaje en TODAS las PCs, y se los
// devuelven cuando termina la escena o se cierra la pantalla de la tarea. Quien está lejos no ve
// ninguna de las dos (ver own_pace), así que se quedaba bloqueado. Aquí:
//   * lejos, esas órdenes no se cumplen; las que devuelven el control sí, siempre;
//   * si llegaron antes de saber que la misión era de otro, se deshacen.

#include <cstdint>

namespace so::player_freedom {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::player_freedom
