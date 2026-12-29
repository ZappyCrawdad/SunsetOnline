#pragma once

// Para pruebas (carpeta_propia=1): el juego con el mod usa su propia carpeta de partidas.
//
// El juego guarda en el perfil de Windows (AppData\Local\Sunset\Saves), sin
// importar en qué carpeta esté instalado. Por eso la copia de pruebas y la original
// de Steam compartían la misma partida. Con este módulo el juego recibe otra carpeta
// base, junto al mod, y la original solo se LEE: la primera vez copiamos de ahí
// las partidas que ya tenías.

#include "core/memory.hpp"

#include <filesystem>

namespace so::own_saves {

// Llamar cuanto antes: el juego pregunta por la carpeta una sola vez, al arrancar.
void Init(const memory::Module& exe, const std::filesystem::path& modFolder);

// Segunda barrera: si el juego ya había preguntado, corrige la ruta que guardó.
void Tick();

}  // namespace so::own_saves
