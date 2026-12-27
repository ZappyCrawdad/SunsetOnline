#include "core/memory.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>

namespace so::memory {
namespace {

// Un byte del patrón; "wildcard" significa que cualquier valor sirve.
struct PatternByte {
  uint8_t value = 0;
  bool wildcard = false;
};

std::optional<std::vector<PatternByte>> ParsePattern(std::string_view text) {
  std::vector<PatternByte> bytes;
  size_t i = 0;
  while (i < text.size()) {
    if (text[i] == ' ') {
      ++i;
      continue;
    }
    if (i + 1 >= text.size()) {
      return std::nullopt;  // Un byte siempre son dos caracteres.
    }
    const std::string_view token = text.substr(i, 2);
    if (token == "??") {
      bytes.push_back({0, true});
    } else {
      char* end = nullptr;
      const std::string hex(token);
      const unsigned long value = std::strtoul(hex.c_str(), &end, 16);
      if (end != hex.c_str() + 2) {
        return std::nullopt;
      }
      bytes.push_back({static_cast<uint8_t>(value), false});
    }
    i += 2;
  }
  if (bytes.empty()) {
    return std::nullopt;
  }
  return bytes;
}

bool IsReadable(DWORD protect) {
  if (protect & (PAGE_GUARD | PAGE_NOACCESS)) {
    return false;
  }
  constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                              PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return (protect & kReadable) != 0;
}

bool Matches(const uint8_t* data, const std::vector<PatternByte>& pattern) {
  for (size_t i = 0; i < pattern.size(); ++i) {
    if (!pattern[i].wildcard && data[i] != pattern[i].value) {
      return false;
    }
  }
  return true;
}

// Recorre el módulo región a región y solo mira las que se pueden leer:
// leer una página protegida haría crashear el juego.
std::optional<uintptr_t> Scan(const Module& module, const std::vector<PatternByte>& pattern) {
  const uintptr_t end = module.base + module.size;
  uintptr_t cursor = module.base;

  while (cursor < end) {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<void*>(cursor), &info, sizeof(info)) == 0) {
      break;
    }
    const uintptr_t regionStart = reinterpret_cast<uintptr_t>(info.BaseAddress);
    const uintptr_t regionEnd = std::min(regionStart + info.RegionSize, end);

    if (info.State == MEM_COMMIT && IsReadable(info.Protect) && regionEnd - regionStart >= pattern.size()) {
      const auto* data = reinterpret_cast<const uint8_t*>(regionStart);
      const size_t last = (regionEnd - regionStart) - pattern.size();
      for (size_t i = 0; i <= last; ++i) {
        if (Matches(data + i, pattern)) {
          return regionStart + i;
        }
      }
    }
    cursor = regionEnd;
  }
  return std::nullopt;
}

}  // namespace

std::optional<Module> MainModule() {
  HMODULE handle = GetModuleHandleW(nullptr);
  if (!handle) {
    return std::nullopt;
  }
  const auto base = reinterpret_cast<uintptr_t>(handle);
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  return Module{base, nt->OptionalHeader.SizeOfImage};
}

bool SafeCopy(uintptr_t address, void* out, size_t size) {
  SIZE_T read = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), out, size, &read) &&
         read == size;
}

bool SafeWrite(uintptr_t address, const void* data, size_t size) {
  SIZE_T written = 0;
  return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address), data, size, &written) &&
         written == size;
}

std::optional<uintptr_t> FindPattern(const Module& module, std::string_view pattern) {
  const auto parsed = ParsePattern(pattern);
  if (!parsed) {
    return std::nullopt;
  }
  return Scan(module, *parsed);
}

std::optional<uintptr_t> FindString(const Module& module, std::string_view text) {
  std::vector<PatternByte> bytes;
  bytes.reserve(text.size() + 1);
  for (const char c : text) {
    bytes.push_back({static_cast<uint8_t>(c), false});
  }
  bytes.push_back({0, false});  // El cero final evita encontrar "-lan" dentro de "-lan_mode".
  return Scan(module, bytes);
}

std::optional<std::string> ClassName(const Module& module, uintptr_t object) {
  const auto inModule = [&](uintptr_t address) { return Contains(module, address); };

  // objeto -> tabla virtual -> justo antes está el "Complete Object Locator".
  const auto vtable = SafeRead<uintptr_t>(object);
  if (!vtable || !inModule(*vtable)) {
    return std::nullopt;
  }
  const auto locator = SafeRead<uintptr_t>(*vtable - sizeof(uintptr_t));
  if (!locator || !inModule(*locator)) {
    return std::nullopt;
  }

  // En 64 bits el locator guarda distancias (RVA) en lugar de punteros.
  const auto signature = SafeRead<uint32_t>(*locator);
  const auto typeRva = SafeRead<uint32_t>(*locator + 12);
  if (!signature || *signature != 1 || !typeRva) {
    return std::nullopt;
  }

  // El nombre decorado empieza 16 bytes después: ".?AVModeGameplay@@".
  char raw[128] = {};
  if (!SafeCopy(module.base + *typeRva + 16, raw, sizeof(raw) - 1)) {
    return std::nullopt;
  }
  std::string name(raw);
  if (name.rfind(".?AV", 0) == 0 || name.rfind(".?AU", 0) == 0) {
    name.erase(0, 4);
  }
  if (const auto end = name.find("@@"); end != std::string::npos) {
    name.erase(end);
  }
  return name;
}

std::string Describe(const Module& module, uintptr_t address, std::string_view label) {
  if (Contains(module, address)) {
    return std::format("{}+0x{:X}", label, address - module.base);
  }
  return std::format("0x{:X}", address);
}

}  // namespace so::memory
