#pragma once

// El anfitrión mantiene cargadas las zonas de la ciudad que necesitan los demás.
//
// La ciudad está dividida en zonas. El juego original jugaba Chaos Squad en servidores
// que tenían cargada la ciudad entera. Aquí el anfitrión es un jugador, y solo carga las
// zonas que lo rodean. Eso causaba tres problemas:
//
//   * Un invitado no activa una zona hasta que el anfitrión la tiene. Si se adelantaba,
//     veía la ciudad borrosa y no podía columpiarse ni deslizarse por los rieles.
//   * Al descargar una zona, el anfitrión borra también a quien esté parado en ella. Si se
//     adelantaba, los exploradores de "Escort the Scouts" se borraban para todos.
//   * Si alguien moría lejos del punto de control, el juego no lo encontraba y reiniciaba
//     el mundo de todos.
//
// Solución: el anfitrión también carga las zonas alrededor de cada invitado (siempre) y, en
// Chaos Squad, las de cada aliado de la misión y la del punto donde se reaparece.
// El juego no tiene sitio para muchas a la vez, así que hay un límite: van las más cercanas.

#include <cstdint>

namespace so::zone_keeper {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::zone_keeper
