#pragma once

// Los jugadores de la partida, también los de otras PCs. Solo desde el hilo del juego.

#include "game/session.hpp"

#include <cstdint>

namespace so::game::players {

// Recorrerlos igual que lo hace el juego.
struct Iterator {
  void* list;
  uint32_t handle;
  int32_t index;
};
inline constexpr uintptr_t kBeginRva = 0x12A8FB0;
inline constexpr uintptr_t kIsValidRva = 0x12A91A0;
inline constexpr uintptr_t kNextRva = 0x12A91C0;
inline constexpr uintptr_t kResolveHandleRva = 0x198BF80;
inline constexpr uintptr_t kActorIdRva = 0x12A9D10;
inline constexpr uintptr_t kActorTableRva = 0x316BD50;
inline constexpr uintptr_t kFindActorRva = 0x1290530;
inline constexpr uintptr_t kActorPositionRva = 0x1CE1C0;

// Recorre solo los de esta PC.
inline constexpr uintptr_t kBeginLocalRva = 0x12A9030;
inline constexpr uintptr_t kIsLocalValidRva = 0x12A91B0;

// El número del jugador de esta PC, o 0 si todavía no hay.
inline uint32_t LocalHandle(uintptr_t exeBase) {
  Iterator it{};
  reinterpret_cast<void* (*)(void*, Iterator*)>(exeBase + kBeginLocalRva)(
      reinterpret_cast<void*>(exeBase + session::kPlayerListRva), &it);
  return reinterpret_cast<bool (*)(Iterator*)>(exeBase + kIsLocalValidRva)(&it) ? it.handle : 0;
}

// El personaje de un jugador, o nullptr si todavía no tiene, por ejemplo mientras carga la ciudad.
inline void* ActorOf(uintptr_t exeBase, uint32_t handle) {
  void* player = handle ? reinterpret_cast<void* (*)(uint32_t*)>(exeBase + kResolveHandleRva)(&handle) : nullptr;
  if (!player) {
    return nullptr;
  }
  uint32_t id = 0;
  reinterpret_cast<uint32_t* (*)(void*, uint32_t*)>(exeBase + kActorIdRva)(player, &id);
  return id != 0 ? reinterpret_cast<void* (*)(void*, uint32_t)>(exeBase + kFindActorRva)(
                       reinterpret_cast<void*>(exeBase + kActorTableRva), id)
                 : nullptr;
}

// Llama a fn(número del jugador, posición) con cada uno. La posición es nullptr si
// todavía no tiene personaje, por ejemplo mientras carga la ciudad.
template <class Fn>
void ForEach(uintptr_t exeBase, Fn fn) {
  Iterator it{};
  reinterpret_cast<void* (*)(void*, Iterator*)>(exeBase + kBeginRva)(
      reinterpret_cast<void*>(exeBase + session::kPlayerListRva), &it);
  while (reinterpret_cast<bool (*)(Iterator*)>(exeBase + kIsValidRva)(&it)) {
    void* actor = ActorOf(exeBase, it.handle);
    fn(it.handle, actor ? reinterpret_cast<const float* (*)(void*)>(exeBase + kActorPositionRva)(actor) : nullptr);
    reinterpret_cast<void* (*)(Iterator*)>(exeBase + kNextRva)(&it);
  }
}

}  // namespace so::game::players
