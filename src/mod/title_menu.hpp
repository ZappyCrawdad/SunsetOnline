#pragma once

// Agrega opciones al menú principal: jugar Pelotón Caos, abrir su sala (chaos_lobby.hpp), y si
// esta PC es anfitrión o invitado. Esta última cambia al pulsarla y se guarda en el .ini.
//
// El menú es un archivo de Flash (title.gfx). En Xbox traía la de Pelotón Caos;
// en PC quedó el texto traducido, pero no la opción. Cuando el juego abre el archivo
// cambiamos, solo en memoria, la función que arma la lista. No se modifica
// ningún archivo del juego.
//
// Al elegir Pelotón Caos, el menú manda su comando. Nosotros apuntamos el modo que quiere
// el jugador y hacemos lo mismo que "Continuar".

#include <cstdint>

namespace so::title_menu {

void Init(uintptr_t exeBase);
void Tick();

// true si las opciones están puestas en el menú. Si no lo están (por ejemplo, otra
// versión del juego), "Continuar" sigue entrando a Chaos Squad como antes.
bool Ready();

}  // namespace so::title_menu
