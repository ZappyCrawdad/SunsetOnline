#pragma once

// Evita que un invitado se quede cargando para siempre al unirse.
//
// Al entrar, el invitado pide las partes de la ciudad que rodean el último punto
// de control y espera a que lleguen. Pero solo llegan las que el anfitrión tiene
// cargadas, que son las que rodean a su personaje. Si el anfitrión ya se alejó de
// ese punto, la espera no termina nunca. Lo mismo pasa con partes de la ciudad que
// cambian con la historia: el invitado pedía versiones que el anfitrión ya quitó.
//
//   * El anfitrión manda su posición a los demás por la sala de Steam.
//   * El invitado carga la ciudad alrededor de esa posición, y con las mismas
//     versiones que el anfitrión.
//   * Si aun así algo no llega, el mundo empieza sin esa parte; el juego la carga
//     después, cuando el personaje ya está dentro.

#include "core/memory.hpp"

#include <array>
#include <optional>

namespace so::guest_world {

using Position = std::array<float, 3>;

// Dónde está el jugador de esta PC. Solo desde el hilo del juego.
std::optional<Position> MyPosition();

// Lo último que dijo el anfitrión, si es reciente (solo llega por Steam, no por LAN).
std::optional<Position> HostPosition();

// Dónde se cargó la ciudad al entrar a la partida de otro. Se entrega una sola vez por carga.
std::optional<Position> TakeStart();

void Init(const memory::Module& exe);
void Tick();

}  // namespace so::guest_world
