#include "core/import_hook.hpp"

#include <windows.h>

#include <algorithm>
#include <cstring>

namespace so::hook {
namespace {

// Las tablas de importaciones suelen estar en páginas de datos. Pero Sunset.exe
// viene cifrado y, según cómo se descifre en cada arranque, la tabla puede
// acabar en páginas marcadas también como ejecutables. Por eso miramos
// cualquier página legible del exe: un puntero de 8 bytes que coincide justo
// con la dirección de una función de Windows no aparece por casualidad.
bool IsReadable(const MEMORY_BASIC_INFORMATION& info) {
  if (info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
    return false;
  }
  constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return (info.Protect & kReadable) != 0;
}

bool WritePointer(uintptr_t slot, const void* value) {
  DWORD oldProtect = 0;
  if (!VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    return false;
  }
  // Escritura atómica: un puntero alineado se escribe de una sola vez, así
  // ningún hilo del juego ve medio puntero viejo y medio nuevo.
  InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot), const_cast<void*>(value));
  VirtualProtect(reinterpret_cast<void*>(slot), sizeof(void*), oldProtect, &oldProtect);
  return true;
}

}  // namespace

int RedirectImport(const memory::Module& module, const void* original, const void* replacement) {
  if (!original || !replacement) {
    return 0;
  }
  int changed = 0;
  const uintptr_t end = module.base + module.size;
  uintptr_t cursor = module.base;

  while (cursor < end) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<void*>(cursor), &info, sizeof(info)) == 0) {
      break;
    }
    const uintptr_t regionStart = reinterpret_cast<uintptr_t>(info.BaseAddress);
    const uintptr_t regionEnd = std::min(regionStart + info.RegionSize, end);

    if (IsReadable(info)) {
      // Los punteros de la tabla están alineados a 8 bytes.
      for (uintptr_t slot = regionStart; slot + sizeof(void*) <= regionEnd; slot += sizeof(void*)) {
        const void* value = nullptr;
        std::memcpy(&value, reinterpret_cast<const void*>(slot), sizeof(value));
        if (value == original && WritePointer(slot, replacement)) {
          ++changed;
        }
      }
    }
    cursor = regionEnd;
  }
  return changed;
}

}  // namespace so::hook
