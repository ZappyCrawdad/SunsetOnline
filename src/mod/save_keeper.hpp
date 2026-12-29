#pragma once

// Cuida los archivos de las partidas guardadas (los de la carpeta propia, ver own_saves).
//
// Cada vez que el juego guarda, escribe un archivo nuevo y BORRA el anterior. Si
// el nuevo sale mal (por ejemplo, porque el juego se cerró a medias), ya no queda
// ninguno bueno y la campaña empieza desde cero. Con este módulo el juego nunca
// borra una partida:
//   - La que borra se mueve a la carpeta SunsetOnline_partidas, junto al juego.
//   - Si es la última completa que queda, o la que acaba de escribir, se deja donde está.
//   - La campaña con la que entraste a Chaos Squad no se mueve hasta que vuelves
//     a la campaña y el juego la guarda de nuevo.

#include "core/memory.hpp"

#include <filesystem>

namespace so::save_keeper {

void Init(const memory::Module& exe, const std::filesystem::path& modFolder);
void Tick();  // Instala el desvío cuando la tabla de funciones del juego está lista.

}  // namespace so::save_keeper
