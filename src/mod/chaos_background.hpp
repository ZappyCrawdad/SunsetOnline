#pragma once

// El fondo de la pantalla de Pelotón Caos.
//
// El juego solo sabe mostrar imágenes de su propio archivo. Usamos una que quedó
// olvidada de una demostración (nadie la muestra) y, cuando el juego la carga,
// le damos nuestros píxeles. La nuestra está en chaos_squad_fondo.bc7, junto al
// mod; se crea con tools/make_background.py. Sin ese archivo no cambia nada.

#include <cstdint>
#include <filesystem>
#include <string_view>

namespace so::chaos_background {

inline constexpr std::string_view kTexturePath = "\\ui\\textures\\loading\\e3\\e3loadbunny.texture";

void Init(uintptr_t exeBase, const std::filesystem::path& modDirectory);
void Tick();

// true si tenemos la imagen y podemos ponerla.
bool Available();

}  // namespace so::chaos_background
