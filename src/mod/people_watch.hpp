#pragma once

// Diagnóstico: por qué al invitado le faltan personas o enemigos que el anfitrión sí ve.
//
// Lo que se crea durante la partida lo maneja el anfitrión, y el juego le manda al
// invitado una copia. Esa copia puede faltar por tres motivos, y aquí se apunta cuál:
//   * El invitado no pudo crearla.
//   * Se creó, pero luego se quitó: lo pidió el anfitrión, o el invitado descargó esa
//     zona de la ciudad.
//   * El anfitrión sigue mandando noticias de alguien que aquí ya no está.
//
// Solo mira y escribe en el log; no cambia nada del juego.

#include <cstdint>

namespace so::people_watch {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::people_watch
