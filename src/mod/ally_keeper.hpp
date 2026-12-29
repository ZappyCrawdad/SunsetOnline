#pragma once

// Evita que los aliados de una misión (los exploradores de "Escort the Scouts")
// desaparezcan en Chaos Squad.
//
// La ciudad está dividida en zonas. El juego original jugaba Chaos Squad en servidores
// que tenían cargada la ciudad entera. Aquí el anfitrión es un jugador, y solo carga las
// zonas que lo rodean. Cuando descarga una, borra también a quien esté parado en ella: si
// el anfitrión se adelanta, la escolta se borra para todos y la misión no puede seguir.
//
// Solución: el anfitrión también mantiene cargada la zona en la que está cada aliado.

#include <cstdint>

namespace so::ally_keeper {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::ally_keeper
