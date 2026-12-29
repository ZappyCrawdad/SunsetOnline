#pragma once

// Las escenas del anfitrión, bien vistas en las PCs invitadas:
//
// 1. Una escena puede empezar antes de que esta PC haya cargado esa parte de la
//    ciudad. El juego leía un archivo que aún no estaba y se cerraba. Ahora la
//    escena espera a su archivo.
// 2. La primera toma de la cámara no llegaba: el invitado seguía viendo a su
//    personaje hasta el siguiente corte.
//
// Idea y direcciones: Sunset Overdrive Reborn (MIT), ver THIRD-PARTY-NOTICES.md.

#include <cstdint>

namespace so::cinematic_sync {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::cinematic_sync
