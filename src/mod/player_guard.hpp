#pragma once

// Vigila dónde está el jugador durante una partida de Chaos Squad.
//
//   - Apunta en el log cada teletransporte y cada salto brusco de posición.
//   - Ignora los teletransportes al centro exacto del mapa (0, 0, 0). Es lo que
//     sale cuando el juego busca un lugar que no está cargado, y ahí no hay suelo.
//   - El juego crea al jugador en ese mismo centro. En cuanto aparece ahí, lo
//     llevamos a su punto de aparición, antes de que empiece a caer.
//   - Si aun así el jugador cae por debajo del mapa, lo devuelve a su punto de
//     aparición.

#include <array>
#include <cstdint>

namespace so::player_guard {

// Matriz 4x4 del juego: los números 12, 13 y 14 son la posición x, y, z.
using Matrix = std::array<float, 16>;

// HeroWarpProcessor::Warp(procesador, matriz, bandera, acompañante, número): el
// paso final de los teletransportes que piden los guiones de las misiones.
extern const uintptr_t kWarpRva;
extern const std::array<uint8_t, 10> kWarpExpected;
void WarpDetour(void* processor, const Matrix* where, bool flag, void* attachedTo, uint32_t extra);
extern void (*g_originalWarp)(void*, const Matrix*, bool, void*, uint32_t);

void Init(uintptr_t exeBase);

// El personaje del primer jugador (el de esta PC), o nullptr si aún no existe.
// Llamar solo desde el hilo del juego.
void* LocalActor();

// El juego acaba de elegir dónde aparece el jugador.
void OnSpawn(const Matrix& where);

// Llamar en cada vuelta del director, en el hilo del juego.
void Update(float dt);

}  // namespace so::player_guard
