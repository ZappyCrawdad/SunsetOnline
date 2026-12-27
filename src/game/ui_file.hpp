#pragma once

// Archivos de la interfaz del juego (los menús de Flash).
//
// El juego los abre de dos maneras: desde la memoria o directo del disco. Estas
// funciones sirven para los dos: leen el contenido completo de uno abierto y
// crean otro, igual de válido para el juego, a partir de unos bytes nuestros.

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace so::game::ui_file {

// Lee el archivo completo (el juego lo acaba de abrir). Vacío si algo falla.
std::optional<std::vector<uint8_t>> ReadAll(void* file);

// Crea un archivo en memoria con esos bytes. Los bytes deben seguir existiendo
// mientras el juego lo use. nullptr si no se pudo.
void* CreateFromMemory(uintptr_t exeBase, std::span<const uint8_t> bytes);

// Avisa al juego de que ya no usamos ese archivo, para que lo cierre.
void Release(uintptr_t exeBase, void* file);

}  // namespace so::game::ui_file
