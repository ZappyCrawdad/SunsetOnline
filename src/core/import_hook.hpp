#pragma once

// "Enganchar" una función de Windows que usa el juego, sin tocar su código.
//
// Cuando Sunset.exe llama a, por ejemplo, sendto(), no salta directo a
// ws2_32.dll: lee la dirección de una tabla del exe (la "tabla de
// importaciones" o IAT). Si cambiamos esa dirección por la de nuestra función,
// el juego nos llama a nosotros, y nosotros llamamos a la original.
//
// Ventajas frente a parchear código: no modifica instrucciones (el exe está
// protegido y ofuscado), solo afecta a las llamadas del exe y se deshace
// volviendo a poner el puntero original.

#include "core/memory.hpp"

namespace so::hook {

// Cambia, dentro del módulo, cada puntero igual a `original` por `replacement`.
// Devuelve cuántos cambió (0 = el módulo no usa esa función).
int RedirectImport(const memory::Module& module, const void* original, const void* replacement);

}  // namespace so::hook
