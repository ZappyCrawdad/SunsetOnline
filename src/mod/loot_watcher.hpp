#pragma once

// Anota cómo van los puntos en las misiones de recolectar (Scavenger Scramble).
//
// Cada ronda pide una parte de los puntos repartidos por el mapa: 60 % en la
// primera, y luego 65, 75, 80 y 85 %. La primera dura 90 segundos; cada una de
// las siguientes da el tiempo que sobró más 30. Con este registro se ve si
// faltaron puntos o si los de algún jugador no se están contando.

#include <cstdint>

namespace so::loot_watcher {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::loot_watcher
