#pragma once

// Al morir en la historia en grupo, cada quien reaparece cerca de donde murió.
//
// El juego usa el último punto de control de la misión, que es del anfitrión. A un
// invitado que andaba lejos lo mandaba junto a él. Y si esa parte de la ciudad no estaba
// cargada, reiniciaba el mundo entero, con el mismo resultado. Ahora se busca el punto de
// control más cercano de la ciudad que esta PC sí tiene cargada.

#include <cstdint>

namespace so::respawn {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::respawn
