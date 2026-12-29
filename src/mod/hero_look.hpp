#pragma once

// Hace que tu personaje aparezca siempre con su propio cuerpo.
//
// La partida guardada recuerda cuál de los 4 cuerpos elegiste. Al entrar en una
// partida en red, el juego se lo pide al anfitrión; si esa petición no llega a
// tiempo, el anfitrión elige un cuerpo AL AZAR. Tu cabeza y tu ropa acababan
// puestas sobre un cuerpo que no es el tuyo, y se veía una mezcla de los dos.
// Justo antes de crear al personaje, corregimos el cuerpo si no es el guardado.

#include <cstdint>

namespace so::hero_look {

void Init(uintptr_t exeBase);
void Tick();  // Instala el desvío cuando el código está listo.

}  // namespace so::hero_look
