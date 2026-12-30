#pragma once

// La pestaña "Pelotón Caos" del menú de pausa, como en Xbox.
//
// La pantalla sigue en el juego de PC, pero le quitaron la pestaña que la abre.
// Aquí la recuperamos (ver game/pause_menu_patch.hpp). Al elegir jugar se
// abre la sala (mod/chaos_lobby.hpp). Para cambiar de modo salimos al menú principal
// igual que la opción del juego, y mod/mode_switch empieza el otro en cuanto está listo.
//
// También hace que Esc cierre la tabla de puntuación de Pelotón Caos.

#include <cstdint>
#include <filesystem>

namespace so::chaos_tab {

void Init(uintptr_t exeBase, const std::filesystem::path& modDirectory);
void Tick();

}  // namespace so::chaos_tab
