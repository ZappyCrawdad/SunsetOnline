#pragma once

// Repara la lista de huecos libres para objetos del juego (personajes, cajas,
// adornos de la calle...).
//
// El juego guarda sus objetos en una tabla con sitio para 49152. Los huecos
// libres forman una cadena: cada uno apunta al siguiente. Jugando en red, a
// veces algo escribe encima de un hueco libre y la cadena se rompe. Antes la
// dábamos por vacía: el juego ya no podía crear nada y se cerraba poco después.
// Ahora, si la cadena está rota, la armamos de nuevo mirando la tabla.

#include <cstdint>

namespace so::actor_pool {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::actor_pool
