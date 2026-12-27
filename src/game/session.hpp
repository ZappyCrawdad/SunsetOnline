#pragma once

// Preguntas sencillas sobre la partida que está en marcha.

#include "core/memory.hpp"
#include "game/net_info.hpp"

namespace so::game::session {

inline constexpr uintptr_t kPlayerListRva = 0x3539700;
inline constexpr size_t kPlayerTableOffset = 0x108;   // Puntero a la tabla de jugadores...
inline constexpr size_t kPlayerTableCountOffset = 0x78;  // ...y cuántos hay en ella.

// Cuántos jugadores hay en la partida, contando el de esta PC. Es el mismo
// número que el juego anuncia a quien busca partidas, y vale tanto para el
// anfitrión como para los invitados.
inline uint32_t PlayerCount(uintptr_t exeBase) {
  const auto table = memory::SafeRead<uintptr_t>(exeBase + kPlayerListRva + kPlayerTableOffset).value_or(0);
  return table ? memory::SafeRead<uint32_t>(table + kPlayerTableCountOffset).value_or(0) : 0;
}

inline bool PlayingAlone(uintptr_t exeBase) { return PlayerCount(exeBase) <= 1; }

// ¿Está el juego dentro de una partida (propia o de otro)?
inline bool InGame(uintptr_t exeBase) {
  return memory::SafeRead<uint32_t>(exeBase + net::kGameNetStateRva).value_or(0) == net::kGameNetStateInSession;
}

}  // namespace so::game::session
