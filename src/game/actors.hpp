#pragma once

// Los actores del juego: todo lo que hay en el mundo (personas, coches, puertas...).
//
// Un actor se puede nombrar de tres maneras:
//   * Referencia: su hueco en la tabla de ESTA PC. En otra PC el mismo número es otra cosa.
//   * Número de archivo: el que trae en los archivos de la ciudad. Igual en todas las PCs.
//   * Número de red: el que reparte el anfitrión a lo que comparte con los demás.

#include <cstddef>
#include <cstdint>

namespace so::game::actors {

struct Model {
  uint8_t unknown[0x72];
  uint16_t flags;
};
inline constexpr uint16_t kModelHidden = 0x20;

struct Actor {
  Model* model;
  uint16_t flags;
  uint8_t unknown0[2];
  uint32_t index;       // Los 20 bits de abajo: su hueco en la tabla.
  uint16_t generation;  // Cambia cada vez que el hueco se vuelve a usar.
  uint8_t unknown1[0x90 - 0x12];
  uint32_t netId;
  uint8_t unknown2[0xA0 - 0x94];
};
static_assert(offsetof(Actor, index) == 0x0C && offsetof(Actor, generation) == 0x10 && offsetof(Actor, netId) == 0x90);
static_assert(sizeof(Actor) == 0xA0);

inline constexpr uint16_t kOn = 1;
inline constexpr uint16_t kFree = 0x400;   // El hueco no tiene un actor.
inline constexpr uint16_t kBusy = 0x1400;  // Lo están encendiendo, apagando o borrando.
inline constexpr uint32_t kNoNetId = 0xFFFFFFFF;

inline constexpr uintptr_t kFindByRefRva = 0x17EE710;
inline constexpr uintptr_t kFileIdRva = 0x17F0990;
inline constexpr uintptr_t kFindByFileIdRva = 0x12568B0;
inline constexpr uintptr_t kFileIdTableRva = 0x42790D8;
inline constexpr uintptr_t kSlotsRva = 0x4278FD0;
inline constexpr uintptr_t kSlotCountRva = 0x4278FEC;

inline bool IsOn(const Actor* a) { return a->flags & kOn; }
inline bool IsShown(const Actor* a) { return !(a->model->flags & kModelHidden); }
inline bool IsShared(const Actor* a) { return a->netId != kNoNetId; }

// El modelo empieza con su matriz de 4x4; la última fila es la posición (x, y, z).
inline const float* PositionOf(const Actor* a) { return reinterpret_cast<const float*>(a->model) + 12; }

inline uint32_t RefOf(const Actor* a) { return ((a->generation & 0x7FFU) << 20) | (a->index & 0xFFFFF); }

inline Actor* FindByRef(uintptr_t exeBase, uint32_t ref) {
  return ref ? reinterpret_cast<Actor* (*)(const uint32_t*)>(exeBase + kFindByRefRva)(&ref) : nullptr;
}

inline uint64_t FileIdOf(uintptr_t exeBase, Actor* a) {
  return reinterpret_cast<uint64_t (*)(Actor*)>(exeBase + kFileIdRva)(a);
}

// Lo creado durante la partida (enemigos, jugadores, premios) no viene en los archivos.
inline bool ComesFromFiles(uint64_t fileId) {
  const auto kind = fileId >> 48;
  return kind != 0 && kind != 0xF;
}

inline Actor* FindByFileId(uintptr_t exeBase, uint64_t fileId) {
  Actor** found = fileId ? reinterpret_cast<Actor** (*)(uintptr_t, uint64_t)>(exeBase + kFindByFileIdRva)(
                               exeBase + kFileIdTableRva, fileId)
                         : nullptr;
  return found ? *found : nullptr;
}

// Llama a fn(actor) con cada actor que existe ahora. Recorre toda la tabla: no usar en cada fotograma.
template <class Fn>
void ForEach(uintptr_t exeBase, Fn fn) {
  auto* slots = *reinterpret_cast<Actor**>(exeBase + kSlotsRva);
  const uint32_t count = *reinterpret_cast<const uint32_t*>(exeBase + kSlotCountRva);
  if (!slots || count > 0x100000) {
    return;
  }
  for (uint32_t i = 0; i < count; ++i) {
    Actor& a = slots[i];
    if ((a.generation & 0x7FF) != 0 && !(a.flags & kFree) && (a.index & 0xFFFFF) == i) {
      fn(a);
    }
  }
}

}  // namespace so::game::actors
