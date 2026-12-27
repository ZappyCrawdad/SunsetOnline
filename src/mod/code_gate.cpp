#include "mod/code_gate.hpp"

#include "core/byte_patch.hpp"
#include "core/log.hpp"

#include <array>
#include <cstdint>

namespace so {
namespace {

// Una de las últimas funciones del código del juego.
constexpr uintptr_t kLastFunctionRva = 0x23E7F80;
constexpr std::array<uint8_t, 15> kLastFunctionBytes{
    0x48, 0x8D, 0x05, 0x91, 0x55, 0x7C, 0x00,  // lea rax, [...]
    0x48, 0x89, 0x05, 0xA2, 0xF4, 0x45, 0x01,  // mov [...], rax
    0xC3,                                      // ret
};
constexpr int kWarnTicks = 120;  // Alrededor de 1 minuto.

}  // namespace

bool CodeGate::Tick() {
  if (open_) {
    return true;
  }
  ++ticks_;
  if (endReadable_) {
    // Dejamos pasar una vuelta más, por si el juego aún estaba terminando.
    open_ = true;
    log::Info("[Inicio] El código del juego está completo; instalo los cambios");
    return true;
  }
  endReadable_ = hook::BytesMatch(exe_.base + kLastFunctionRva, kLastFunctionBytes);
  if (!endReadable_ && ticks_ == kWarnTicks) {
    log::Warn("[Inicio] El código del juego sigue sin estar listo; el mod no cambia nada mientras tanto");
  }
  return false;
}

}  // namespace so
