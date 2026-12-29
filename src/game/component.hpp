#pragma once

// Buscar un componente de un actor por su tipo. Llamar solo desde el hilo del juego.

#include <cstddef>
#include <cstdint>

namespace so::game {

// Hay dos listas de componentes, según el actor. nullptr si no lo tiene.
inline void* FindComponent(uintptr_t exeBase, void* actor, uintptr_t typeRva) {
  constexpr size_t kIndexedListOffset = 0x80;
  constexpr size_t kIndexedCountOffset = 0x88;
  constexpr size_t kPlainListOffset = 0x58;
  constexpr uintptr_t kFindIndexedRva = 0x198B8C0;
  constexpr uintptr_t kFindPlainRva = 0x17EBE20;
  using FindFn = void* (*)(void* list, void* type);

  auto* bytes = static_cast<uint8_t*>(actor);
  void* type = reinterpret_cast<void*>(exeBase + typeRva);
  const bool indexed = *reinterpret_cast<const uint16_t*>(bytes + kIndexedCountOffset) != 0;
  return indexed ? reinterpret_cast<FindFn>(exeBase + kFindIndexedRva)(bytes + kIndexedListOffset, type)
                 : reinterpret_cast<FindFn>(exeBase + kFindPlainRva)(bytes + kPlainListOffset, type);
}

}  // namespace so::game
