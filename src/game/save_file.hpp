#pragma once

// El contenido de una partida guardada (Sunset_<fecha>.save), sin tocar el disco.
//
// Es un archivo por secciones: "1TAD", una tabla que dice qué secciones trae y dónde,
// las secciones, y al final una suma de comprobación de todo lo anterior.
//
// El formato y la idea de unir dos partidas vienen de Sunset Overdrive Reborn
// (KowabungaOfficial, licencia MIT; ver THIRD-PARTY-NOTICES.md).

#include <optional>
#include <string>
#include <string_view>

namespace so::game::save_file {

// Está completa: ni vacía, ni cortada, ni dañada.
bool IsWhole(std::string_view save);

// La partida `character` (dinero, armas, ropa, nivel...) con la historia de `story`:
// sus misiones y la misión que tenía pendiente. nullopt si alguna no es como esperamos.
std::optional<std::string> WithStoryOf(std::string_view character, std::string_view story);

}  // namespace so::game::save_file
