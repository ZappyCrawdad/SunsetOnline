#pragma once

// Solo observa: apunta en el log cada cambio de estado de las escenas
// (cinemáticas) del juego, para saber por qué algunas no se ven en grupo.

#include <cstdint>

namespace so::cinematic_watch {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::cinematic_watch
