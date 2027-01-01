#pragma once

// "Ana se unió a la partida": un aviso en pantalla cada vez que alguien entra o se va.
//
// Se fija en la lista de jugadores del propio juego, así que vale para Steam y para la red
// local, en la historia y en Pelotón Caos. Cada PC lo revisa por su cuenta: todos lo ven.

#include <cstdint>

namespace so::player_notices {

void Init(uintptr_t exeBase);

}  // namespace so::player_notices
