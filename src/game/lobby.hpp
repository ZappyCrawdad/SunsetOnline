#pragma once

// La sala del menú principal (ModeLobby). Avanza por pasos: prepara la red,
// lee las partidas guardadas y espera a que el jugador elija.

#include <cstddef>
#include <cstdint>

namespace so::game::lobby {

inline constexpr uintptr_t kRva = 0x3C46500;

inline constexpr size_t kRunningOffset = 0x08;
inline constexpr int32_t kRunning = 4;  // Si no, el paso puede ser el de la vez anterior.

inline constexpr size_t kStateOffset = 0x14;
inline constexpr int32_t kStartNetwork = 2;  // Llama a "hospedar" si no hay partida de red.
inline constexpr int32_t kLoadingSave = 4;
inline constexpr int32_t kWaiting = 5;  // Ya leyó las partidas guardadas y espera a que el jugador elija.

// Solo desde el hilo del juego.
inline int32_t& Field(void* lobby, size_t offset) {
  return *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(lobby) + offset);
}
inline int32_t& State(void* lobby) { return Field(lobby, kStateOffset); }
inline bool IsWaiting(void* lobby) { return Field(lobby, kRunningOffset) == kRunning && State(lobby) == kWaiting; }

}  // namespace so::game::lobby
