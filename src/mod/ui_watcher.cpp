#include "mod/ui_watcher.hpp"

#include "core/log.hpp"

#include <cstdint>
#include <format>

namespace so {
namespace {

// Descubierto con los volcados de la PC 2 (ver game_fixes.cpp, arreglos 3 a 7).
constexpr uint32_t kUiManagerRva = 0x4338B08;  // g_uiManager: puntero al gestor de la interfaz.
constexpr uint32_t kStackDataOffset = 0x390;   // Pila de pantallas: inicio del arreglo...
constexpr uint32_t kStackCountOffset = 0x398;  // ...y cuántas hay.
constexpr uint32_t kEntrySize = 0x310;         // Tamaño de cada elemento de la pila.
constexpr uint64_t kMaxListed = 12;            // No listamos más (si hay más, algo va mal).

}  // namespace

UiWatcher::UiWatcher(const memory::Module& exe) : exe_(exe) {}

std::string UiWatcher::Describe() const {
  const auto ui = memory::SafeRead<uintptr_t>(exe_.base + kUiManagerRva);
  if (!ui || *ui == 0) {
    return "no existe";
  }
  const auto data = memory::SafeRead<uintptr_t>(*ui + kStackDataOffset);
  const auto count = memory::SafeRead<uint64_t>(*ui + kStackCountOffset);
  if (!data || !count) {
    return "no se pudo leer";
  }
  std::string text = std::format("{} pantallas", *count);
  for (uint64_t i = 0; i < *count && i < kMaxListed && *data != 0; ++i) {
    const auto screen = memory::SafeRead<uintptr_t>(*data + i * kEntrySize);
    if (!screen || *screen == 0) {
      text += " | (vacía)";
      continue;
    }
    if (const auto name = memory::ClassName(exe_, *screen)) {
      text += " | " + *name;
    } else {
      const auto vtable = memory::SafeRead<uintptr_t>(*screen).value_or(0);
      text += " | " + memory::Describe(exe_, vtable, "vtable Sunset.exe");
    }
  }
  return text;
}

void UiWatcher::Tick() {
  std::string now = Describe();
  if (now != last_) {
    log::Info("[interfaz] {}", now);
    last_ = std::move(now);
  }
}

}  // namespace so
