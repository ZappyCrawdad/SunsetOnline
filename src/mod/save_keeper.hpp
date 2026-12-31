#pragma once

// Cuida los archivos de las partidas guardadas, sin cambiar cómo guarda el juego.
//
// Cada vez que el juego guarda, escribe un archivo nuevo y BORRA el anterior. Si el nuevo
// sale mal, ya no queda ninguno bueno y la campaña empieza desde cero. Con este módulo:
//   - Lo que el juego borra se mueve a SunsetOnline_partidas, junto al juego.
//   - Si es la última completa que queda, o la que acaba de escribir, se deja donde está.
//   - Las partidas dañadas no salen en la lista: "Continuar" usa la última completa.
//   - Al abrir el juego se copia la carpeta de partidas a SunsetOnline_respaldos.
//   - En la partida de otro y en Pelotón Caos se guarda aparte (ver session_saves).

#include "core/memory.hpp"

#include <filesystem>

namespace so::save_keeper {

// Llamar antes de que el juego lea sus partidas: recupera la sesión que no terminó.
void Init(const memory::Module& exe, const std::filesystem::path& modFolder, int instance);
void Tick();  // Instala los desvíos cuando la tabla de funciones del juego está lista.

}  // namespace so::save_keeper
