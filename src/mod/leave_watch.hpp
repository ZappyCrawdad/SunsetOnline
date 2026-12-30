#pragma once

// Diagnóstico: por qué el juego cerró la partida en red de esta PC.
//
// Si la cierra el anfitrión, los invitados se quedan sin partida y vuelven al menú. El
// juego la cierra desde varios sitios (una cabina de fotos, un menú, la red...) y siempre
// con la misma función: aquí se apunta cuál de ellos fue. No cambia nada del juego.

#include <cstdint>

namespace so::leave_watch {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::leave_watch
