#include "mod/actor_pool.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <array>
#include <cstddef>

namespace so::actor_pool {
namespace {

// CreateActor(tabla, salida, datos): saca un hueco de la lista y crea ahí el objeto.
constexpr uintptr_t kCreateRva = 0x1817300;
constexpr std::array<uint8_t, 15> kCreateExpected{
    0x48, 0x89, 0x5C, 0x24, 0x10,  // mov [rsp+0x10], rbx
    0x48, 0x89, 0x74, 0x24, 0x18,  // mov [rsp+0x18], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using CreateFn = void* (*)(void* table, void* out, void* data);

// Un hueco de la tabla. Cuando está libre, `next` es el siguiente hueco libre.
struct Slot {
  Slot* next;
  uint16_t flags;
  uint8_t rest[0xA0 - 0x0A];
};
static_assert(sizeof(Slot) == 0xA0);
constexpr uint16_t kInUse = 0x200;

// La parte de la tabla (en +0x890) que lleva la cuenta de los huecos.
struct FreeList {
  Slot* slots;
  Slot* first;
  Slot* last;
  int32_t used;
  int32_t capacity;
};
constexpr size_t kFreeListOffset = 0x890;
static_assert(offsetof(FreeList, capacity) == 0x8AC - kFreeListOffset);

constexpr int kMaxLogs = 20;

uintptr_t g_exeBase = 0;
bool g_hooked = false;
CreateFn g_original = nullptr;
int g_repairs = 0;  // Solo se usa en el hilo del juego.

bool IsFreeSlot(const FreeList& list, const Slot* slot) {
  const auto offset = reinterpret_cast<uintptr_t>(slot) - reinterpret_cast<uintptr_t>(list.slots);
  return offset % sizeof(Slot) == 0 && offset / sizeof(Slot) < static_cast<uintptr_t>(list.capacity) &&
         (slot->flags & kInUse) == 0;
}

bool IsBroken(const FreeList& list) {
  if (!list.slots || list.capacity <= 0) {
    return false;  // La tabla aún no existe.
  }
  // Vacía de verdad: no hay primero ni último.
  return list.first ? !IsFreeSlot(list, list.first) : list.last != nullptr;
}

void Rebuild(FreeList& list) {
  const auto* damaged = list.first;
  const int32_t usedBefore = list.used;
  list.first = nullptr;
  list.last = nullptr;
  list.used = list.capacity;
  for (int32_t i = 0; i < list.capacity; ++i) {
    Slot* slot = &list.slots[i];
    if (slot->flags & kInUse) {
      continue;
    }
    slot->next = nullptr;
    (list.last ? list.last->next : list.first) = slot;
    list.last = slot;
    --list.used;
  }
  if (++g_repairs <= kMaxLogs) {
    log::Warn("[Objetos] La lista de huecos libres estaba dañada (0x{:X}); la armé de nuevo: {} de {} en uso (antes decía {})",
              reinterpret_cast<uintptr_t>(damaged), list.used, list.capacity, usedBefore);
  }
}

void* CreateDetour(void* table, void* out, void* data) {
  auto& list = *reinterpret_cast<FreeList*>(static_cast<uint8_t*>(table) + kFreeListOffset);
  if (IsBroken(list)) {
    Rebuild(list);
  }
  return g_original(table, out, data);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Objetos", "crear objeto", g_exeBase + kCreateRva, kCreateExpected, &CreateDetour, &g_original);
  }
}

}  // namespace so::actor_pool
