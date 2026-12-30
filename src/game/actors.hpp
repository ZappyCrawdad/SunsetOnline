#pragma once

// Los actores del juego: todo lo que hay en el mundo (personas, coches, puertas...).
//
// Un actor se puede nombrar de tres maneras:
//   * Referencia: su hueco en la tabla de ESTA PC. En otra PC el mismo número es otra cosa.
//   * Número de archivo: el que trae en los archivos de la ciudad. Igual en todas las PCs.
//   * Número de red: el que reparte el anfitrión a lo que comparte con los demás.

#include "core/memory.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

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

inline constexpr uintptr_t kAllyBotTypeRva = 0x3D58F20;  // El componente de los aliados que acompañan o defienden.

inline bool IsOn(const Actor* a) { return a->flags & kOn; }
inline bool IsShown(const Actor* a) { return !(a->model->flags & kModelHidden); }
inline bool IsShared(const Actor* a) { return a->netId != kNoNetId; }

// El modelo empieza con su matriz de 4x4; la última fila es la posición (x, y, z).
inline const float* PositionOf(const Actor* a) { return reinterpret_cast<const float*>(a->model) + 12; }

// El nombre que trae el actor, o "sin nombre".
inline std::string NameOf(const Actor* a) {
  constexpr size_t kNameOffset = 0x98;
  char name[64]{};
  const auto text = memory::SafeRead<uintptr_t>(reinterpret_cast<uintptr_t>(a) + kNameOffset).value_or(0);
  return text && memory::SafeCopy(text, name, sizeof(name) - 1) && name[0] ? name : "sin nombre";
}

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

// Llama a fn(actor) con los actores que existen ahora en los huecos [first, last). Devuelve cuántos huecos hay.
template <class Fn>
uint32_t ForEachIn(uintptr_t exeBase, uint32_t first, uint32_t last, Fn fn) {
  auto* slots = *reinterpret_cast<Actor**>(exeBase + kSlotsRva);
  const uint32_t count = *reinterpret_cast<const uint32_t*>(exeBase + kSlotCountRva);
  if (!slots || count > 0x100000) {
    return 0;
  }
  for (uint32_t i = first; i < std::min(last, count); ++i) {
    Actor& a = slots[i];
    if ((a.generation & 0x7FF) != 0 && !(a.flags & kFree) && (a.index & 0xFFFFF) == i) {
      fn(a);
    }
  }
  return count;
}

// Con todos. Recorre la tabla entera: no usar en cada fotograma.
template <class Fn>
void ForEach(uintptr_t exeBase, Fn fn) {
  ForEachIn(exeBase, 0, UINT32_MAX, fn);
}

// Recorre la tabla poco a poco, un trozo por fotograma, para que el juego no dé tirones.
class SlowScan {
 public:
  // Devuelve true cuando termina una vuelta completa.
  template <class Fn>
  bool Step(uintptr_t exeBase, Fn fn) {
    const uint32_t last = next_ + kSlotsPerStep;
    const uint32_t count = ForEachIn(exeBase, next_, last, fn);
    next_ = last < count ? last : 0;
    return next_ == 0;
  }
  void Restart() { next_ = 0; }

 private:
  static constexpr uint32_t kSlotsPerStep = 2000;
  uint32_t next_ = 0;
};

}  // namespace so::game::actors
