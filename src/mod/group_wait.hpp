#pragma once

// Cerrar la sala de Pelotón Caos no es salir del grupo.
//
// Quien la cierra sigue jugando mientras espera, y ya no veía nada que se lo dijera. Aquí
// sale un aviso de vez en cuando, hasta que empiece la partida, vuelva a abrir la sala o deje
// el grupo. Cuando el anfitrión empieza, un invitado que esperaba en su propia partida entra solo.

#include <cstdint>

namespace so::group_wait {

void Init(uintptr_t exeBase);

}  // namespace so::group_wait
