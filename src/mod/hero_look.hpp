#pragma once

// Cuida el aspecto del jugador (cuerpo, cabeza y ropa) en Chaos Squad.
//
// Al crear al personaje, el juego puede ponerle primero un aspecto de fábrica y
// después el de la partida guardada, sin quitar el anterior: quedan mezclados.
// Cuando el personaje ya está listo, le pedimos al juego que quite todo y lo
// vista otra vez solo con lo que lleva equipado. Son los mismos pasos que el
// juego ya hace con los jugadores que entran por la red.
//
// También apunta en el log cada cambio de aspecto, para saber quién lo pidió.

#include <cstdint>

namespace so::hero_look {

void Init(uintptr_t exeBase);  // Llamar antes de frame_events::Tick.
void Tick();                   // Instala los desvíos cuando el código está listo.

}  // namespace so::hero_look
