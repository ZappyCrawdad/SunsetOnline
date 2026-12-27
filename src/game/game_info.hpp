#pragma once

// Lo que sabemos de Sunset.exe. Es la misma información que
// ghidra_scripts/symbols.csv; si cambias algo aquí, cámbialo también allí.

#include "core/memory.hpp"

#include <cstdint>
#include <span>

namespace so::game {

// Fecha de compilación guardada en la cabecera del exe. Identifica la versión
// de Steam que analizamos (diciembre de 2018).
inline constexpr uint32_t kSupportedTimestamp = 0x5C096926;

// Una variable global del juego, guardada como distancia desde el inicio del
// exe (RVA). La dirección real cambia en cada arranque por el ASLR; la
// distancia no.
struct KnownGlobal {
  const char* name;
  uintptr_t rva;
  size_t size;  // 1 = byte, 4 = dword.
};

std::span<const KnownGlobal> KnownGlobals();

// Objeto global que decide en qué "modo" está el juego (arranque, carga,
// partida, lobby...). Sus modos son clases que heredan de ModeBase.
inline constexpr uintptr_t kModeControlRva = 0x3C463C0;
inline constexpr size_t kModeControlScanSize = 0x800;  // Bytes del objeto que revisamos.

// Campos de GameModeControl (ver symbols.csv).
inline constexpr uintptr_t kModeTableOffset = 0x88;      // 6 punteros, uno por modo, en el orden de GameMode.
inline constexpr uintptr_t kCurrentModeOffset = 0xB8;    // Puntero al modo activo.
inline constexpr uintptr_t kRequestedModeOffset = 0xC8;  // Índice del modo al que cambiar (-1 = ninguno).

// Índices de modo que usa el juego. Los sacamos del orden de la tabla y de
// ModeBoot, que pide el 2 (Lobby) al terminar de arrancar.
enum class GameMode : int32_t {
  Boot = 0,
  DebugFrontend = 1,
  Lobby = 2,
  Loading = 3,
  Gameplay = 4,
  FullscreenMovie = 5,
};

uint32_t ExeTimestamp(const memory::Module& module);

// true si el modo activo del juego es `mode` (por ejemplo, el menú principal).
bool IsCurrentMode(const memory::Module& exe, GameMode mode);
bool IsSupportedVersion(const memory::Module& module);

}  // namespace so::game
