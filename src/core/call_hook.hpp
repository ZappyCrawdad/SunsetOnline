#pragma once

// Desvía UNA llamada concreta del juego hacia una función nuestra.
//
// En x64, "call función" son 5 bytes: E8 + la distancia hasta la función. Aquí
// solo cambiamos esa distancia. Es menos invasivo que modificar la función
// original, que sigue intacta y se puede llamar cuando haga falta.

#include "core/memory.hpp"

#include <cstdint>
#include <span>

namespace so::hook {

enum class CallHookResult {
  Installed,
  NotReady,  // En esa dirección no está (todavía) la llamada esperada. No se tocó nada.
  Failed,    // Windows no dejó reservar o escribir memoria. No se tocó nada.
};

// callSite: dirección de la instrucción E8. expectedTarget: a dónde debe
// apuntar ahora; si no coincide, no se modifica nada.
CallHookResult RedirectCall(uintptr_t callSite, uintptr_t expectedTarget, const void* replacement);

// Desvía una FUNCIÓN entera del juego hacia `replacement`.
//
// `expected` son los primeros bytes de la función (al menos 5). Deben ser
// instrucciones completas que no dependan de su posición (sin saltos ni
// direcciones relativas), porque las copiamos tal cual a un "trampolín":
//   [bytes originales] + jmp a (función + expected.size())
// Llamar al trampolín equivale a llamar a la función original. Lo devolvemos
// en `original`. Si los bytes no coinciden, no se toca nada (NotReady).
CallHookResult HookFunction(uintptr_t function, std::span<const uint8_t> expected, const void* replacement,
                            void** original);

// Copia `code` a una página ejecutable nueva a menos de 2 GB de `origin`
// (para poder llegar a ella con un salto "jmp rel32"). nullptr si no se pudo.
void* AllocateCodeNear(uintptr_t origin, const void* code, size_t size);

}  // namespace so::hook
