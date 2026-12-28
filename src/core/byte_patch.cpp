#include "core/byte_patch.hpp"

#include "core/memory.hpp"

#include <windows.h>

#include <cstring>
#include <vector>

namespace so::hook {

bool BytesMatch(uintptr_t address, std::span<const uint8_t> expected) {
  std::vector<uint8_t> current(expected.size());
  return !expected.empty() && memory::SafeCopy(address, current.data(), current.size()) &&
         std::memcmp(current.data(), expected.data(), expected.size()) == 0;
}

PatchResult PatchBytes(uintptr_t address, std::span<const uint8_t> expected, std::span<const uint8_t> replacement) {
  if (expected.size() != replacement.size() || expected.empty()) {
    return PatchResult::Failed;
  }
  if (!BytesMatch(address, expected)) {
    return PatchResult::NotReady;
  }
  auto* target = reinterpret_cast<void*>(address);
  DWORD old = 0;
  if (!VirtualProtect(target, replacement.size(), PAGE_EXECUTE_READWRITE, &old)) {
    return PatchResult::Failed;
  }
  std::memcpy(target, replacement.data(), replacement.size());
  VirtualProtect(target, replacement.size(), old, &old);
  FlushInstructionCache(GetCurrentProcess(), target, replacement.size());
  return PatchResult::Applied;
}

PatchResult ReplaceFunctionPointer(uintptr_t slot, uintptr_t expected, uintptr_t replacement) {
  const auto bytes = [](const uintptr_t& pointer) {
    return std::span(reinterpret_cast<const uint8_t*>(&pointer), sizeof(pointer));
  };
  return PatchBytes(slot, bytes(expected), bytes(replacement));
}

}  // namespace so::hook
