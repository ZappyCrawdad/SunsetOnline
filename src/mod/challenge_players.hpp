#pragma once

// Quién participa en un desafío de la ciudad: quien lo eligió y los que estén cerca de él.
//
// El juego guarda los participantes en una máscara (un bit por jugador) y la manda a todas las
// PCs. Con ella decide a quién le pregunta, a quién lleva al inicio y a quién vigila para que no
// se aleje. Quien queda fuera sigue con lo suyo: aquí quitamos también lo que el juego le pone a
// todos sin mirar la máscara (el fundido, la pantalla de carga y el marcador).

#include <cstdint>

namespace so::challenge_players {

// La máscara de quien eligió el desafío, más los jugadores que tiene cerca.
uint64_t WithNearby(uint64_t players);

// ¿El desafío está en marcha sin el jugador de esta PC?
bool LeftOut(void* tracker);

// Llama a update() sin que el desafío de otros tape la pantalla de esta PC.
void UpdateLeftOut(void* tracker, void (*update)(void* tracker, float seconds), float seconds);

// Quita el telón negro que quedó puesto al cerrar los resultados. Se llama cuando el desafío ya no existe.
void ReleaseCurtain(void* tracker);

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::challenge_players
