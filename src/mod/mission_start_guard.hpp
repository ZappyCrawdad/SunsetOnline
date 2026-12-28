#pragma once

// Vigila que las misiones de Pelotón Caos arranquen completas.
//
// Una misión arranca en dos pasos: la cuenta regresiva de 15 s termina con la
// señal "Start Mission" y, tras unos dibujos de presentación, otra señal
// enciende el objetivo. En "Derribar las torretas" (RS_A1_DESTROY_BUNKER) el
// búnker está apagado hasta esa segunda señal: no tiene barra de vida y no
// recibe daño. Si no llega, la mandamos nosotros.
//
// También apunta en el log las señales y el daño a los objetivos, para saber
// qué pasó en una partida que no podemos ver.

#include <cstdint>

namespace so::mission_start_guard {

void Init(uintptr_t exeBase);  // Llamar antes del primer Tick de frame_events.
void Tick();

// El juego manda una señal de misión (hilo del juego). text puede ser nulo.
void OnSignal(uint32_t name, bool overNetwork, const char* text);

}  // namespace so::mission_start_guard
