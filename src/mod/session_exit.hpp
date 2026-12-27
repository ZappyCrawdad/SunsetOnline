#pragma once

// Una salida para Chaos Squad: mantener pulsado Back + Start en el mando (o
// Ctrl + F10 en el teclado) vuelve al menú principal. Usa la misma función que
// los guiones del juego ("End Level (MainMenu)").

#include <cstdint>

namespace so::session_exit {

void Init(uintptr_t exeBase, bool enabled);

// Llamar en cada vuelta del director, en el hilo del juego.
void Update(void* gameManager);

}  // namespace so::session_exit
