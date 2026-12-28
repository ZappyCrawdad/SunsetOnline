#include "mod/cinematic_watch.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"

#include <array>
#include <string>

namespace so::cinematic_watch {
namespace {

// Cinematic::SetState(escena, estado): el juego la usa para cada paso de una escena.
constexpr uintptr_t kSetStateRva = 0x19A0160;
constexpr std::array<uint8_t, 8> kSetStateExpected{
    0x40, 0x53,              // push rbx
    0x56,                    // push rsi
    0x57,                    // push rdi
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
};
constexpr uintptr_t kStateNamesRva = 0x37DBAA8;  // Puntero a la lista de nombres de los estados.
constexpr int kStateCount = 14;

using SetStateFn = void (*)(void* cinematic, int state);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
SetStateFn g_original = nullptr;

std::string StateName(int state) {
  if (state < 0 || state >= kStateCount) {
    return std::to_string(state);
  }
  const auto names = memory::SafeRead<uintptr_t>(g_exeBase + kStateNamesRva).value_or(0);
  const auto name = names ? memory::SafeRead<uintptr_t>(names + 8 * static_cast<uintptr_t>(state)).value_or(0) : 0;
  if (!name) {
    return std::to_string(state);
  }
  std::string text;
  for (int i = 0; i < 48; ++i) {
    const char c = memory::SafeRead<char>(name + i).value_or(0);
    if (c == 0) {
      break;
    }
    text.push_back(c);
  }
  return text.empty() ? std::to_string(state) : text;
}

void SetStateDetour(void* cinematic, int state) {
  log::Info("[Escena] {:X}: orden {} ({})", reinterpret_cast<uintptr_t>(cinematic) & 0xFFFFFF, state,
            StateName(state));
  g_original(cinematic, state);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Escena", "cambio de estado de las escenas", g_exeBase + kSetStateRva, kSetStateExpected,
                             &SetStateDetour, &g_original);
  }
}

}  // namespace so::cinematic_watch
