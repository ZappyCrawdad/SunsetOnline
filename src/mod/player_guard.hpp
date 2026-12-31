#pragma once

// Vigila dónde está el jugador durante una partida de Chaos Squad.
//
//   - Apunta en el log cada teletransporte y cada salto brusco de posición.
//   - Ignora los teletransportes al centro exacto del mapa (0, 0, 0). Es lo que
//     sale cuando el juego busca un lugar que no está cargado, y ahí no hay suelo.
//   - El juego crea al jugador en ese mismo centro. En cuanto aparece ahí, lo
//     llevamos a su punto de aparición, antes de que empiece a caer.
//   - Al empezar la partida deja la pantalla de carga hasta que esté de pie: a veces el
//     suelo tarda unos segundos más que el juego (spawn_settle.hpp).
//   - Si aun así el jugador cae por debajo del mapa, lo devuelve a su punto de
//     aparición.

#include <array>
#include <cstdint>

namespace so::player_guard {

// Matriz 4x4 del juego: los números 12, 13 y 14 son la posición x, y, z.
using Matrix = std::array<float, 16>;

// HeroWarpProcessor::Warp(procesador, matriz, banderas, acompañante, número): el
// paso final de los teletransportes que piden los guiones de las misiones.
extern const uintptr_t kWarpRva;
extern const std::array<uint8_t, 10> kWarpExpected;
void WarpDetour(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra);
extern void (*g_originalWarp)(void*, const Matrix*, uint8_t, void*, uint32_t);

void Init(uintptr_t exeBase);

// El juego acaba de elegir dónde aparece el jugador.
void OnSpawn(const Matrix& where);

// Llamar en cada vuelta del director, en el hilo del juego.
void Update(float dt);

}  // namespace so::player_guard
