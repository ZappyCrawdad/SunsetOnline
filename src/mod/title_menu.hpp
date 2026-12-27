#pragma once

// Agrega "JUGAR PELOTÓN CAOS" al menú principal.
//
// El menú es un archivo de Flash (title.gfx). En Xbox traía esa opción; en PC
// quedó el texto traducido, pero no la opción. Cuando el juego abre el archivo
// cambiamos, solo en memoria, la función que arma la lista. No se modifica
// ningún archivo del juego.
//
// Al elegirla, el menú manda el comando PLAY_CHAOS. Nosotros apuntamos que el
// jugador quiere Chaos Squad y hacemos lo mismo que "Continuar".

#include <cstdint>

namespace so::title_menu {

void Init(uintptr_t exeBase);
void Tick();

// true si la opción está puesta en el menú. Si no lo está (por ejemplo, otra
// versión del juego), "Continuar" sigue entrando a Chaos Squad como antes.
bool Ready();

}  // namespace so::title_menu
