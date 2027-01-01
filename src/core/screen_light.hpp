#pragma once

// Qué tan clara se ve la pantalla del juego. Solo calcula un promedio: no guarda ninguna imagen.
// Tarda lo que un fotograma, así que no conviene llamarlo desde el hilo del juego.

#include <optional>

namespace so::screen_light {

// De 0 (negro) a 255 (blanco). Vacío si el juego no es la ventana que está al frente.
std::optional<int> Average();

}  // namespace so::screen_light
