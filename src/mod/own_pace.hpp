#pragma once

// Cada quien a su ritmo: en la historia, lo que hace el anfitrión lejos de aquí no
// mueve al jugador de esta PC.
//
// Los guiones de una misión están pensados para un jugador: ponen la escena, funden a
// negro y llevan a TODOS al mismo lugar. Un invitado que andaba lejos veía y escuchaba
// una escena ajena, y aparecía de golpe junto al anfitrión. A veces la ciudad de allá
// todavía no estaba cargada en su PC, y entonces caía por debajo del mapa.
//
// Si el invitado está cerca, participa como siempre. Si está lejos, esta PC se salta la
// escena, el fundido (ver black_screen) y el teletransporte.

#include <cstdint>

namespace so::own_pace {

// ¿Es un invitado de la historia que anda lejos del anfitrión?
bool Apart();

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::own_pace
