#pragma once

// Cambios pequeños en un menú de Flash (.gfx) que ya está en memoria.
//
// El código de un menú (ActionScript 3) guarda sus textos en una lista y sus
// funciones como bytes. Si algo crece, hay que corregir los tamaños que el
// archivo lleva apuntados; de eso se encarga este módulo. No usa nada de
// Windows ni del juego, así que se puede probar por separado.

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace so::game::flash {

using Bytes = std::vector<uint8_t>;

// Agrega un número con el formato de ActionScript (7 bits por byte).
void AppendNumber(Bytes& out, uint32_t value);

// Agrega textos al final de la lista de textos del código. Devuelve el número
// del primero (los demás van seguidos), o nullopt sin tocar nada si el archivo
// no tiene la forma esperada.
std::optional<uint32_t> AddStrings(Bytes& file, std::span<const std::string_view> texts);

// Cambia el principio de una función: `original` tiene que ser justo donde
// empieza su código y aparecer una sola vez. `replacement` puede medir distinto.
bool ReplaceMethodStart(Bytes& file, std::span<const uint8_t> original, std::span<const uint8_t> replacement);

// Cambia un trozo de una función. `start` son los primeros bytes de su código (una
// sola función del archivo debe empezar así) y `original` el trozo, que debe
// aparecer una sola vez en ella. Si `replacement` mide distinto, no puede haber
// saltos del código que pasen por encima del trozo.
bool ReplaceInMethod(Bytes& file, std::span<const uint8_t> start, std::span<const uint8_t> original,
                     std::span<const uint8_t> replacement);

// Cambia un trozo de la línea de tiempo de un símbolo del escenario (un "sprite"),
// por ejemplo para colocar en él un objeto más. `original` son etiquetas completas
// que deben aparecer una sola vez dentro del símbolo; `replacement` puede medir distinto.
// Si el símbolo quedara dañado, devuelve false sin tocar nada.
bool ReplaceInSprite(Bytes& file, uint16_t spriteId, std::span<const uint8_t> original,
                     std::span<const uint8_t> replacement);

// Cambia unos bytes por otros de la misma longitud. Deben aparecer una sola vez.
bool ReplaceBytes(Bytes& file, std::span<const uint8_t> original, std::span<const uint8_t> replacement);

}  // namespace so::game::flash
