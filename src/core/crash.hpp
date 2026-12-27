#pragma once

// Registrador de crashes: si el juego se cae, escribe en el log dónde y por qué,
// y guarda un volcado (.dmp) que se puede abrir con x64dbg o Visual Studio.

#include "core/memory.hpp"

#include <filesystem>

namespace so::crash {

void Install(const memory::Module& exe, const std::filesystem::path& dumpFile);

// Para cuando el juego se congela (no hay excepción que capturar): pausa un
// momento cada hilo del juego, escribe en el log dónde está cada uno y guarda
// un volcado aparte (SunsetOnline_hang.dmp) si writeDump es true.
void ReportAllThreads(bool writeDump = true);

}  // namespace so::crash
