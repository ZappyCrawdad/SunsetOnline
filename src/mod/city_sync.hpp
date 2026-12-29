#pragma once

// Los invitados ven en la ciudad los mismos objetos que el anfitrión.
//
// La ciudad tiene miles de guiones ("¿ya se hizo esta misión? entonces quita la
// decoración"). El juego solo los ejecuta en la PC del anfitrión, y no le cuenta el
// resultado a nadie. Por eso el invitado veía los objetos tal como vienen de fábrica,
// por ejemplo la decoración de la Defensa Nocturna.
//
//   * El anfitrión apunta qué objetos encienden, apagan, enseñan, esconden o quitan
//     los guiones, con el número que tienen en los archivos (igual en todas las PCs).
//   * Manda esa lista a los invitados por la sala de Steam.
//   * El invitado deja su copia de cada objeto igual, en cuanto la tiene cargada.
//
// Lo que se crea durante la partida (enemigos, jugadores, premios) no entra aquí: de
// eso ya se encarga el juego.
//
// Basado en worldsync.cpp de Sunset Overdrive Reborn (ver THIRD-PARTY-NOTICES.md).

#include <cstdint>

namespace so::city_sync {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::city_sync
