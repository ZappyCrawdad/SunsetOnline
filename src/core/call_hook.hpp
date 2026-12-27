#pragma once

// Desvía UNA llamada concreta del juego hacia una función nuestra.
//
// En x64, "call función" son 5 bytes: E8 + la distancia hasta la función. Aquí
// solo cambiamos esa distancia. Es menos invasivo que modificar la función
// original, que sigue intacta y se puede llamar cuando haga falta.

#include "core/memory.hpp"

#include <cstdint>

namespace so::hook {

enum class CallHookResult {
  Installed,
  NotReady,  // En esa dirección no está (todavía) la llamada esperada. No se tocó nada.
  Failed,    // Windows no dejó reservar o escribir memoria. No se tocó nada.
};

// callSite: dirección de la instrucción E8. expectedTarget: a dónde debe
// apuntar ahora; si no coincide, no se modifica nada.
CallHookResult RedirectCall(uintptr_t callSite, uintptr_t expectedTarget, const void* replacement);

// Copia `code` a una página ejecutable nueva a menos de 2 GB de `origin`
// (para poder llegar a ella con un salto "jmp rel32"). nullptr si no se pudo.
void* AllocateCodeNear(uintptr_t origin, const void* code, size_t size);

}  // namespace so::hook
