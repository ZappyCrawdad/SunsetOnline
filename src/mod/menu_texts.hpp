#pragma once

// Textos de los menús que pone el mod.
//
// - Los de nuestras opciones del menú principal, que el juego no conoce.
// - Los de la opción de pausa que vuelve al menú principal (en Opciones, la
//   última). Sirve también para terminar la partida, pero no lo dejaba claro:
//   durante Chaos Squad se llama "Salir de la partida".

#include <cstdint>
#include <string_view>

namespace so::menu_texts {

inline constexpr std::string_view kOpenWorldKey = "SUNSETONLINE_OPEN_WORLD";
inline constexpr std::string_view kNightDefenseKey = "SUNSETONLINE_NIGHT_DEFENSE";

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::menu_texts
