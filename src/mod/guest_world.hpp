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

namespace so::guest_world {

void Init(const memory::Module& exe);
void Tick();

}  // namespace so::guest_world
