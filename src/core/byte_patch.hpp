#pragma once

// Cambia unos pocos bytes del código del juego, pero solo si ahí están
// exactamente los bytes que esperamos. Si el juego todavía no terminó de
// descifrarse (o es otra versión), no toca nada y devuelve NotReady.

#include <cstdint>
#include <span>

namespace so::hook {

enum class PatchResult {
  Applied,
  NotReady,  // Los bytes actuales no son los esperados. No se tocó nada.
  Failed,    // Windows no dejó escribir. No se tocó nada.
};

// true si en `address` están exactamente esos bytes.
bool BytesMatch(uintptr_t address, std::span<const uint8_t> expected);

PatchResult PatchBytes(uintptr_t address, std::span<const uint8_t> expected, std::span<const uint8_t> replacement);

}  // namespace so::hook
