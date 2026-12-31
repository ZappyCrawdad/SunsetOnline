#pragma once

// Red de seguridad para la historia en grupo: si el jugador de esta PC atraviesa el suelo
// (porque esa parte de la ciudad todavía no estaba cargada), vuelve al último lugar donde
// estuvo de pie. En Chaos Squad lo hace player_guard, que usa su punto de aparición.
// También apunta en el registro los saltos bruscos de posición.

#include <cstdint>

namespace so::fall_rescue {

void Init(uintptr_t exeBase);

}  // namespace so::fall_rescue
