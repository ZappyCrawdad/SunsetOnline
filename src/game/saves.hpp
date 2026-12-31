#pragma once

// Dónde y cuándo guarda el juego.

#include "core/memory.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace so::game::saves {

// La ruta que el juego arma al arrancar: "<perfil>\Sunset\Saves\<usuario>\".
inline constexpr uintptr_t kPathRva = 0x42ABC90;
inline constexpr size_t kPathLength = 0x200;  // En letras; el juego reserva 0x400 bytes.
inline constexpr std::wstring_view kFolder = L"\\Sunset\\Saves\\";

// nullopt si el juego todavía no la arma.
inline std::optional<std::filesystem::path> Folder(uintptr_t exeBase) {
  std::array<wchar_t, kPathLength> text{};
  if (!memory::SafeCopy(exeBase + kPathRva, text.data(), sizeof(text) - sizeof(wchar_t))) {
    return std::nullopt;
  }
  const std::wstring_view path(text.data());
  if (path.find(kFolder) == std::wstring_view::npos) {
    return std::nullopt;
  }
  return std::filesystem::path(path.substr(0, path.find_last_not_of(L'\\') + 1));
}

// ¿Todavía está leyendo o escribiendo una partida? Solo desde el hilo del juego.
inline constexpr uintptr_t kManagerRva = 0x42AC0F0;
inline constexpr uintptr_t kBusyRva = 0x1884960;

inline bool Busy(uintptr_t exeBase) {
  return reinterpret_cast<bool (*)(void*)>(exeBase + kBusyRva)(reinterpret_cast<void*>(exeBase + kManagerRva));
}

}  // namespace so::game::saves
