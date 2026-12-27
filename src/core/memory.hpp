#pragma once

// Utilidades para leer la memoria del juego de forma segura.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace so::memory {

struct Module {
  uintptr_t base = 0;
  size_t size = 0;
};

// El módulo principal (Sunset.exe) tal como está cargado en memoria.
std::optional<Module> MainModule();

// Copia bytes de la memoria sin crashear si la dirección no es válida.
bool SafeCopy(uintptr_t address, void* out, size_t size);

template <class T>
std::optional<T> SafeRead(uintptr_t address) {
  T value{};
  if (!SafeCopy(address, &value, sizeof(T))) {
    return std::nullopt;
  }
  return value;
}

// Escribe bytes en la memoria del juego. Devuelve false si no se pudo.
bool SafeWrite(uintptr_t address, const void* data, size_t size);

template <class T>
bool SafeWriteValue(uintptr_t address, const T& value) {
  return SafeWrite(address, &value, sizeof(T));
}

// Busca un patrón de bytes, por ejemplo "48 8B ?? 24 10". "??" significa
// "cualquier byte". Así encontramos código aunque el juego se actualice y
// cambien las direcciones.
std::optional<uintptr_t> FindPattern(const Module& module, std::string_view pattern);

// Busca un texto terminado en cero, como los nombres de las opciones.
std::optional<uintptr_t> FindString(const Module& module, std::string_view text);

// Nombre de la clase C++ de un objeto (por ejemplo "ModeGameplay"), sacado de
// la información RTTI que el compilador deja en el exe. Solo funciona con
// objetos que tienen funciones virtuales.
std::optional<std::string> ClassName(const Module& module, uintptr_t object);

// Texto legible para una dirección: "Sunset.exe+0x2BCF81" si cae dentro del
// módulo, o la dirección tal cual si no. `label` es el nombre que se muestra.
std::string Describe(const Module& module, uintptr_t address, std::string_view label);

// true si la dirección cae dentro del módulo.
inline bool Contains(const Module& module, uintptr_t address) {
  return address >= module.base && address < module.base + module.size;
}

}  // namespace so::memory
