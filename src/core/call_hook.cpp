#include "core/call_hook.hpp"

#include <windows.h>

#include <array>
#include <cstring>
#include <vector>

#include "core/byte_patch.hpp"

namespace so::hook {
namespace {

constexpr uint8_t kCallOpcode = 0xE8;
constexpr size_t kCallSize = 5;
constexpr uintptr_t kCacheLine = 64;
constexpr uintptr_t kMaxDistance = 0x7FFF0000;  // Un "call" llega a unos 2 GB.

// Reserva una página a menos de 2 GB de `origin`, buscando hacia abajo.
void* AllocateNear(uintptr_t origin) {
  SYSTEM_INFO system{};
  GetSystemInfo(&system);
  const uintptr_t step = system.dwAllocationGranularity;
  uintptr_t address = origin - origin % step;
  while (address > step && origin - (address - step) < kMaxDistance) {
    address -= step;
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) == 0) {
      return nullptr;
    }
    if (info.State != MEM_FREE) {
      // Saltamos de golpe todo el bloque ocupado.
      address = reinterpret_cast<uintptr_t>(info.AllocationBase);
      continue;
    }
    if (void* page = VirtualAlloc(reinterpret_cast<void*>(address), system.dwPageSize, MEM_RESERVE | MEM_COMMIT,
                                  PAGE_READWRITE)) {
      return page;
    }
  }
  return nullptr;
}

// Nuestra DLL puede estar a más de 2 GB, así que ponemos cerca un "puente":
//   mov rax, replacement
//   jmp rax
void* CreateBridge(uintptr_t origin, const void* replacement) {
  std::array<uint8_t, 12> code{0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
  std::memcpy(code.data() + 2, &replacement, sizeof(replacement));
  return AllocateCodeNear(origin, code.data(), code.size());
}

}  // namespace

void* AllocateCodeNear(uintptr_t origin, const void* code, size_t size) {
  SYSTEM_INFO system{};
  GetSystemInfo(&system);
  if (size == 0 || size > system.dwPageSize) {
    return nullptr;
  }
  void* page = AllocateNear(origin);
  if (!page) {
    return nullptr;
  }
  std::memcpy(page, code, size);
  DWORD old = 0;
  if (!VirtualProtect(page, size, PAGE_EXECUTE_READ, &old)) {
    VirtualFree(page, 0, MEM_RELEASE);
    return nullptr;
  }
  FlushInstructionCache(GetCurrentProcess(), page, size);
  return page;
}

CallHookResult RedirectCall(uintptr_t callSite, uintptr_t expectedTarget, const void* replacement) {
  const uintptr_t next = callSite + kCallSize;
  const uintptr_t field = callSite + 1;
  const auto opcode = memory::SafeRead<uint8_t>(callSite);
  const auto distance = memory::SafeRead<int32_t>(field);
  if (!opcode || !distance || *opcode != kCallOpcode || next + static_cast<intptr_t>(*distance) != expectedTarget) {
    return CallHookResult::NotReady;
  }
  // El procesador cambia los 4 bytes de una sola vez si están en la misma línea de caché.
  if (field / kCacheLine != (field + sizeof(LONG) - 1) / kCacheLine) {
    return CallHookResult::Failed;
  }

  void* bridge = CreateBridge(callSite, replacement);
  if (!bridge) {
    return CallHookResult::Failed;
  }
  DWORD old = 0;
  if (!VirtualProtect(reinterpret_cast<void*>(field), sizeof(LONG), PAGE_EXECUTE_READWRITE, &old)) {
    VirtualFree(bridge, 0, MEM_RELEASE);
    return CallHookResult::Failed;
  }
  const auto newDistance = static_cast<LONG>(reinterpret_cast<intptr_t>(bridge) - static_cast<intptr_t>(next));
  InterlockedExchange(reinterpret_cast<volatile LONG*>(field), newDistance);
  VirtualProtect(reinterpret_cast<void*>(field), sizeof(LONG), old, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(callSite), kCallSize);
  return CallHookResult::Installed;
}

CallHookResult HookFunction(uintptr_t function, std::span<const uint8_t> expected, const void* replacement,
                            void** original) {
  constexpr size_t kJumpSize = 5;  // jmp rel32
  if (expected.size() < kJumpSize || !original) {
    return CallHookResult::Failed;
  }
  if (!BytesMatch(function, expected)) {
    return CallHookResult::NotReady;
  }

  // Trampolín: lo que había al principio de la función y un salto absoluto
  // (jmp [rip+0] + dirección de 8 bytes) a la instrucción siguiente.
  std::vector<uint8_t> trampoline(expected.begin(), expected.end());
  const uint8_t jump[] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
  trampoline.insert(trampoline.end(), std::begin(jump), std::end(jump));
  const uintptr_t resume = function + expected.size();
  for (size_t i = 0; i < sizeof(resume); ++i) {
    trampoline.push_back(static_cast<uint8_t>(resume >> (8 * i)));
  }
  void* trampolinePage = AllocateCodeNear(function, trampoline.data(), trampoline.size());
  void* bridge = trampolinePage ? CreateBridge(function, replacement) : nullptr;
  if (!bridge) {
    if (trampolinePage) {
      VirtualFree(trampolinePage, 0, MEM_RELEASE);
    }
    return CallHookResult::Failed;
  }

  // Al principio de la función: "jmp puente" y nops hasta completar.
  std::vector<uint8_t> patch(expected.size(), 0x90);
  const auto distance =
      static_cast<int32_t>(reinterpret_cast<intptr_t>(bridge) - static_cast<intptr_t>(function + kJumpSize));
  patch[0] = 0xE9;
  std::memcpy(patch.data() + 1, &distance, sizeof(distance));
  // `original` se rellena ANTES de activar el desvío: el juego podría
  // llamar a la función justo después del parche.
  *original = trampolinePage;
  if (PatchBytes(function, expected, patch) != PatchResult::Applied) {
    *original = nullptr;
    VirtualFree(bridge, 0, MEM_RELEASE);
    VirtualFree(trampolinePage, 0, MEM_RELEASE);
    return CallHookResult::Failed;
  }
  return CallHookResult::Installed;
}

}  // namespace so::hook
