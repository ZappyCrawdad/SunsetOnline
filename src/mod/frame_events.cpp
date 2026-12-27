#include "mod/frame_events.hpp"

#include "core/hook_installer.hpp"

#include <array>
#include <vector>

namespace so::frame_events {
namespace {

// Update del fundido de la pantalla: el juego lo llama una vez por fotograma.
constexpr uintptr_t kUpdateRva = 0x1950050;
constexpr std::array<uint8_t, 13> kUpdateExpected{
    0x40, 0x53,                                // push rbx
    0x48, 0x83, 0xEC, 0x20,                    // sub rsp, 0x20
    0x0F, 0xB6, 0x81, 0xD5, 0x00, 0x00, 0x00,  // movzx eax, [rcx+0xD5]
};
using UpdateFn = void (*)(void* fade);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
UpdateFn g_originalUpdate = nullptr;
std::vector<Listener> g_listeners;

void UpdateDetour(void* fade) {
  for (const Listener listener : g_listeners) {
    listener();
  }
  g_originalUpdate(fade);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Subscribe(Listener listener) { g_listeners.push_back(listener); }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Fotograma", "aviso de cada fotograma", g_exeBase + kUpdateRva, kUpdateExpected,
                             &UpdateDetour, &g_originalUpdate);
  }
}

}  // namespace so::frame_events
