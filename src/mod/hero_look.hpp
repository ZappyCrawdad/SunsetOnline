#pragma once

// Hace que tu personaje aparezca siempre con su propio cuerpo.
//
// Hay 4 cuerpos, y la partida guardada recuerda el tuyo. Pero el juego tiene dos
// fichas de personaje, una para la campaña y otra para Chaos Squad, y la segunda
// empieza vacía: cuerpo 0, "hombre medio". Al mezclarse las dos, tu cabeza y tu ropa
// acababan sobre un cuerpo ajeno. Copiamos el cuerpo de la campaña a la otra ficha
// al leer la partida y justo antes de crear al personaje.

#include <cstdint>

namespace so::hero_look {

void Init(uintptr_t exeBase);
void Tick();  // Instala el desvío cuando el código está listo.

}  // namespace so::hero_look
