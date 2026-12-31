#pragma once

// La pantalla negra después de recargar la ciudad (al cancelar o repetir una misión).
//
// Tras la carga, el juego pone a cada personaje en su sitio con la pantalla en negro. En grupo,
// además, espera a que terminen TODOS los jugadores: la PC más rápida se quedaba en negro
// esperando a la más lenta. En la historia nadie necesita esperar a nadie, así que cada PC
// quita su negro en cuanto termina lo suyo. En Pelotón Caos se queda como en el original.
//
// También apunta en el registro cuánto dura cada paso ([Recarga]).

#include <cstdint>

namespace so::world_reload {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::world_reload
