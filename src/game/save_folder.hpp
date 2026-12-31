#pragma once

// Los archivos de las partidas guardadas: buscarlos, leerlos, archivarlos y copiarlos.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace so::game::save_folder {

// "Sunset_<fecha>.save". Los ajustes (Sunset_userprefs.save) y Sunset_debug.save no son partidas.
bool IsSave(const std::filesystem::path& path);

std::vector<std::filesystem::path> List(const std::filesystem::path& folder);
std::optional<std::filesystem::path> NewestWhole(const std::filesystem::path& folder);

std::optional<std::string> Read(const std::filesystem::path& save);
bool IsWhole(const std::filesystem::path& save);
bool IsDamaged(const std::filesystem::path& save);  // Se pudo leer, y está cortada o vacía.

// Escribe una partida nueva entera, o nada: un corte a la mitad no deja una dañada.
bool WriteNew(const std::filesystem::path& save, std::string_view data);

// Guarda una copia en el archivo (solo quedan las últimas 500). false si no pudo.
bool CopyToArchive(const std::filesystem::path& save, const std::filesystem::path& archive);
bool MoveToArchive(const std::filesystem::path& save, const std::filesystem::path& archive);

// Copia la carpeta de partidas a una nueva con la fecha, si cambió desde la última copia.
// Quedan las últimas 10. Devuelve la carpeta creada.
std::optional<std::filesystem::path> BackUp(const std::filesystem::path& folder, const std::filesystem::path& backups,
                                            const std::string& date);

}  // namespace so::game::save_folder
