#pragma once

// Instala un desvío de función y lo cuenta en el log. Lo usan todos los
// módulos del mod, para no repetir el mismo código en cada uno.

#include "core/call_hook.hpp"
#include "core/log.hpp"

#include <array>
#include <cstdint>

namespace so::hook {

// Devuelve true cuando ya no hay que volver a intentarlo (instalado o
// imposible) y false si el código del juego aún no está listo en memoria.
// `tag` es la etiqueta del log, por ejemplo "Menú".
template <class Fn, size_t N>
bool Install(const char* tag, const char* name, uintptr_t address, const std::array<uint8_t, N>& expected, Fn detour,
             Fn* original) {
  switch (HookFunction(address, expected, reinterpret_cast<const void*>(detour), reinterpret_cast<void**>(original))) {
    case CallHookResult::NotReady:
      return false;
    case CallHookResult::Installed:
      log::Info("[{}] Desvío de \"{}\" instalado", tag, name);
      return true;
    case CallHookResult::Failed:
      log::Error("[{}] No se pudo instalar el desvío de \"{}\"", tag, name);
      return true;
  }
  return true;
}

}  // namespace so::hook
