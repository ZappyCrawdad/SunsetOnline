#pragma once

// Un único aviso de "empieza un fotograma", en el hilo del juego.
//
// Varias partes del mod necesitan revisar algo en cada fotograma. En vez de que
// cada una cambie el juego por su lado, se apuntan aquí con Subscribe.

#include <cstdint>

namespace so::frame_events {

using Listener = void (*)();

void Init(uintptr_t exeBase);
void Subscribe(Listener listener);  // Llamar antes del primer Tick.
void Tick();

}  // namespace so::frame_events
