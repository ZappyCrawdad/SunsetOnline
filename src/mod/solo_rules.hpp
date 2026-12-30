#pragma once

// Reglas de Chaos Squad cuando se juega solo.
//
// Las misiones fracasan cuando "cae todo el equipo" a la vez. Con un solo
// jugador, eso pasa cada vez que muere. Aquí ignoramos esa regla mientras no
// haya nadie más dentro (tampoco cuenta quien aún está cargando): el jugador
// reaparece y la misión sigue. Las demás
// formas de perder (el tiempo, lo que hay que proteger) no cambian.

#include <cstdint>

namespace so::solo_rules {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::solo_rules
