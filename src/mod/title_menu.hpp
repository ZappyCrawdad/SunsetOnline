#pragma once

// Lo que hace el mod en el menú principal. No agrega opciones: a Pelotón Caos se entra desde
// la pestaña de la pausa (chaos_tab.hpp). Aquí solo se termina lo que empezó en otro lado:
//   * Aceptaste una invitación de Steam: abre la sala de Pelotón Caos o, si el anfitrión
//     juega la campaña, entra a la tuya para unirse a él.
//   * Pulsaste Ctrl + F9 en tu partida: entra otra vez, ahora como invitado.

#include <cstdint>

namespace so::title_menu {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::title_menu
