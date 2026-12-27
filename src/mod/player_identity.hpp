#pragma once

// Quién es cada jugador, según Steam.
//
//   - Al entrar en una partida, cada PC manda su "ficha" (nombre y número). El
//     juego ponía el nombre de Windows y ningún número. Ponemos el nombre y el
//     SteamID de verdad, y así los ven todos los que juegan.
//   - "Ver gamertag" en la puntuación no hacía nada en PC. Ahora abre el perfil
//     de Steam de ese jugador.

#include <cstdint>

namespace so::player_identity {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::player_identity
