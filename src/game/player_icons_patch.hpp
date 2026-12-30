#pragma once

// Los íconos de los demás jugadores en los mapas del juego (map.gfx y radar.gfx).

#include "game/flash_file.hpp"

namespace so::game::player_icons_patch {

inline constexpr int kMaxPlayers = 8;

// Mapa de la pausa: de fábrica solo tiene la flecha de esta PC ("playerIcon0"). Agrega
// "playerIcon1" a "playerIcon8", la misma flecha en otro color, fuera de la vista.
bool AddMapArrows(flash::Bytes& map);

// Minimapa: hace más grande y celeste el punto de los otros jugadores.
bool EnlargeRadarDots(flash::Bytes& radar);

}  // namespace so::game::player_icons_patch
