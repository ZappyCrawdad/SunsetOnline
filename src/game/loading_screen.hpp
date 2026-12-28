#pragma once

// La pantalla de carga del juego. Lleva la cuenta de cuántos la tienen pedida y
// solo se cierra cuando la suelta el último, así que podemos pedirla también.
// Llamar solo desde el hilo del juego.

#include <cstddef>
#include <cstdint>

namespace so::game::loading_screen {

constexpr uintptr_t kScreenRva = 0x3C1F2D0;
constexpr uintptr_t kActivateRva = 0x51FD60;    // Activate(pantalla)
constexpr uintptr_t kDeactivateRva = 0x51FD70;  // Deactivate(pantalla, espera, forzar)
constexpr size_t kRequestsOffset = 0xCC;        // byte: cuántos la tienen pedida.

inline int Requests(uintptr_t exeBase) {
  return *reinterpret_cast<const int8_t*>(exeBase + kScreenRva + kRequestsOffset);
}

inline void Request(uintptr_t exeBase) {
  reinterpret_cast<void (*)(void*)>(exeBase + kActivateRva)(reinterpret_cast<void*>(exeBase + kScreenRva));
}

inline void Release(uintptr_t exeBase) {
  if (Requests(exeBase) > 0) {
    reinterpret_cast<bool (*)(void*, float, bool)>(exeBase + kDeactivateRva)(
        reinterpret_cast<void*>(exeBase + kScreenRva), 0.0f, false);
  }
}

}  // namespace so::game::loading_screen
