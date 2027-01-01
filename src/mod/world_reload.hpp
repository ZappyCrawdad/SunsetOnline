#pragma once

// La pantalla negra después de recargar la ciudad (al cancelar o repetir una misión).
//
// Tras la carga, el juego quita un telón negro que puso sobre la ciudad, pero no lo hace si cree
// que hay una ventana de misión por abrirse. En grupo esa ventana puede ser de otro jugador. Si
// aquí no hay ninguna abierta, el mod quita el telón.
//
// También apunta en el registro cada paso y si la pantalla se ve negra ([Recarga]).

#include <cstdint>

namespace so::world_reload {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::world_reload
