#pragma once

// Los cambios en el menú de pausa para recuperar la pestaña de Pelotón Caos.
//
// La versión de PC conserva esa pantalla completa, pero le quitaron la pestaña
// que la abre. Aquí la volvemos a poner.

#include "game/flash_file.hpp"

#include <string_view>

namespace so::game::pause_menu_patch {

// Agrega la pestaña a la barra de arriba, a la derecha de Marcadores (pauseshell.gfx).
bool AddChaosSquadTab(flash::Bytes& pauseShell);

// Prepara la pantalla de Pelotón Caos (multiplayer.gfx):
//  - El botón de jugar siempre pregunta antes, con el mismo aviso que "volver a
//    la campaña", y manda siempre el mismo comando: "campaign_selected".
//  - No exige la conexión de Xbox: el mod usa la red local o Steam.
bool AdaptChaosSquadScreen(flash::Bytes& chaosScreen);

// La imagen de esa pantalla: usa `texturePath` (de 1920x1080, con transparencia) en
// vez del dibujo de la derecha.
bool UseBackground(flash::Bytes& chaosScreen, std::string_view texturePath);

}  // namespace so::game::pause_menu_patch
