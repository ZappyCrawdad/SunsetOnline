#pragma once

// La pestaña "Pelotón Caos" del menú de pausa, como en Xbox.
//
// La pantalla sigue en el juego de PC, pero le quitaron la pestaña que la abre.
// Aquí la recuperamos (ver game/pause_menu_patch.hpp). Al elegir jugar, salimos
// al menú principal igual que la opción del juego, y mod/title_menu empieza el
// otro modo en cuanto el menú está listo.
//
// También hace que Esc cierre la tabla de puntuación de Pelotón Caos.

#include <cstdint>
#include <filesystem>

namespace so::chaos_tab {

void Init(uintptr_t exeBase, const std::filesystem::path& modDirectory);
void Tick();

}  // namespace so::chaos_tab
