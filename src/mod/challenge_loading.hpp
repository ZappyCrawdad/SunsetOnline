#pragma once

// Evita que el invitado se quede en la pantalla de carga de un desafío.
//
// Cuando alguien abre un desafío, el juego pone la pantalla de carga en todas
// las PCs y la quita cuando aparece "Aceptar / Rechazar". Esa ventana solo sale
// en una PC, así que las demás se quedaban cargando, incluso si se cancelaba.
//
// Aquí el invitado vuelve a ver la ciudad en cuanto el desafío ya cargó.

#include <cstdint>

namespace so::challenge_loading {

void Init(uintptr_t exeBase);
void Tick();

// ¿El jugador de esta PC está en un desafío (cargando, esperando o jugándose)? Solo desde el hilo
// del juego.
bool PlayingHere();

}  // namespace so::challenge_loading
