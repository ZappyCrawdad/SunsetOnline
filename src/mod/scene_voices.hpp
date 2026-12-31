#pragma once

// En una escena, cada PC escucha solo a su propio personaje.
//
// Cada PC pone la escena con su jugador de protagonista, y ese personaje dice los
// diálogos. Pero el juego también manda a las demás PCs todo lo que dice un personaje:
// en la PC 1 se escuchaba además la voz del jugador de la PC 2, incluso a destiempo.
// Aquí los diálogos de las escenas se dicen sin mandarlos. Lo que el personaje dice
// fuera de las escenas se sigue compartiendo.
//
// Idea y direcciones: Sunset Overdrive Reborn (MIT), ver THIRD-PARTY-NOTICES.md.

#include <cstdint>

namespace so::scene_voices {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::scene_voices
