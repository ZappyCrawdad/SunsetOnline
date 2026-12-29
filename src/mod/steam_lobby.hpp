#pragma once

// Sala de Steam para jugar por internet.
//
// El papel sale de mod/lan_role y puede cambiar en el menú principal.
//
//   Anfitrión (lan_role = 2): al abrir su partida crea una sala de Steam solo
//   para amigos. Invita con Ctrl + F10, o desde la lista de amigos de Steam
//   (Shift + Tab).
//   Invitado (lan_role = 5): al aceptar la invitación (o "Unirse a la partida"
//   en Steam) entra a la sala y, ya dentro de su mundo, se une al anfitrión.
//
// Todo el tráfico del juego entre los de la sala pasa por mod/steam_tunnel.

#include "core/memory.hpp"

namespace so::steam_lobby {

void Init(const memory::Module& exe);
void Tick();  // En el bucle del mod (cada medio segundo).

}  // namespace so::steam_lobby
