#include "game/ui_file.hpp"

#include <algorithm>
#include <cstddef>
#include <new>

namespace so::game::ui_file {
namespace {

// Funciones virtuales de un archivo de Scaleform (GFx::File), por posición.
constexpr size_t kGetLengthSlot = 7;  // int64 (archivo)
constexpr size_t kReadSlot = 10;      // int (archivo, destino, cuántos) -> leídos
constexpr int kChunkSize = 0x10000;
constexpr int64_t kMaxSize = 64 * 1024 * 1024;  // Más que esto no es un menú.

// Un archivo que ya está en memoria (la clase ScaleformMemoryFile del juego).
constexpr uintptr_t kMemoryFileVtableRva = 0x28FBA78;
struct MemoryFile {
  uintptr_t vtable;
  int32_t references;
  int32_t padding;
  void* resource;  // nullptr: los bytes no son de un recurso del juego.
  const uint8_t* data;
  int64_t size;
  int64_t position;
};
static_assert(offsetof(MemoryFile, resource) == 0x10);
static_assert(offsetof(MemoryFile, position) == 0x28);
static_assert(sizeof(MemoryFile) == 0x30);

// La memoria de la interfaz. El juego libera el archivo con ella, así que
// también hay que pedirla ahí.
constexpr uintptr_t kUiHeapPtrRva = 0x4596468;
constexpr size_t kAllocateSlot = 0x50 / sizeof(void*);  // (memoria, tamaño, información)
constexpr uintptr_t kReleaseRva = 0x20EADB0;            // Release(objeto)

template <class Fn>
Fn Method(void* object, size_t slot) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[slot]);
}

}  // namespace

std::optional<std::vector<uint8_t>> ReadAll(void* file) {
  // El archivo del disco devuelve un número de 32 bits, por eso el int.
  const int64_t size = Method<int (*)(void*)>(file, kGetLengthSlot)(file);
  if (size <= 0 || size > kMaxSize) {
    return std::nullopt;
  }
  std::vector<uint8_t> bytes(static_cast<size_t>(size));
  const auto read = Method<int (*)(void*, uint8_t*, int)>(file, kReadSlot);
  for (int64_t done = 0; done < size;) {
    const int wanted = static_cast<int>(std::min<int64_t>(kChunkSize, size - done));
    const int got = read(file, bytes.data() + done, wanted);
    if (got <= 0) {
      return std::nullopt;
    }
    done += got;
  }
  return bytes;
}

void* CreateFromMemory(uintptr_t exeBase, std::span<const uint8_t> bytes) {
  void* heap = *reinterpret_cast<void**>(exeBase + kUiHeapPtrRva);
  if (!heap) {
    return nullptr;
  }
  void* memory = Method<void* (*)(void*, size_t, const void*)>(heap, kAllocateSlot)(heap, sizeof(MemoryFile), nullptr);
  if (!memory) {
    return nullptr;
  }
  return new (memory) MemoryFile{
      .vtable = exeBase + kMemoryFileVtableRva,
      .references = 1,
      .padding = 0,
      .resource = nullptr,
      .data = bytes.data(),
      .size = static_cast<int64_t>(bytes.size()),
      .position = 0,
  };
}

void Release(uintptr_t exeBase, void* file) { reinterpret_cast<void (*)(void*)>(exeBase + kReleaseRva)(file); }

}  // namespace so::game::ui_file
