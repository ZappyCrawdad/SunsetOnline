#include "mod/leave_watch.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/session.hpp"

#include <algorithm>
#include <array>

namespace so::leave_watch {
namespace {

// Cierra la partida en red. No recibe nada.
constexpr uintptr_t kCloseSessionRva = 0x552170;
using CloseSessionFn = void (*)();

struct Caller {
  uintptr_t callRva;
  const char* who;
};
constexpr std::array kCallers{
    Caller{0x5A22B8, "vuelta a la campaña (cabina de fotos, su menú o expulsión por inactividad)"},
    Caller{0x5A2427, "vuelta a la campaña (cabina de fotos, su menú o expulsión por inactividad) (sin encontrar partida)"},
    Caller{0x552D19, "la red del juego dio la partida por perdida"},
    Caller{0x556A08, "el juego se suspendió o cambió de usuario"},
    Caller{0x516D83, "orden de un aviso en pantalla"},
    Caller{0x2BCCED, "salida al menú principal"},
    Caller{0x12680F4, "cierre general de la red"},
};
constexpr uintptr_t kCallSize = 5;

// Usar una cabina de fotos: (cabina, quién la usa). En Chaos Squad ofrece volver a la campaña.
constexpr uintptr_t kUseBoothRva = 0x5A30E0;
constexpr std::array<uint8_t, 10> kUseBoothExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+8], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using UseBoothFn = void (*)(void* booth, void* user);

uintptr_t g_base = 0;
std::array<bool, kCallers.size()> g_redirected{};
bool g_boothTried = false;
UseBoothFn g_useBooth = nullptr;

void CloseSessionDetour() {
  const uintptr_t callRva = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - g_base - kCallSize;
  const auto caller = std::ranges::find(kCallers, callRva, &Caller::callRva);
  log::Info("[Partida] El juego cierra la partida en red: {} | jugadores: {}",
            caller != kCallers.end() ? caller->who : "motivo desconocido", game::session::PlayerCount(g_base));
  reinterpret_cast<CloseSessionFn>(g_base + kCloseSessionRva)();
}

void UseBoothDetour(void* booth, void* user) {
  log::Info("[Partida] Alguien usó una cabina de fotos en esta PC");
  g_useBooth(booth, user);
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  for (size_t i = 0; i < kCallers.size(); ++i) {
    if (g_redirected[i]) {
      continue;
    }
    const auto result = hook::RedirectCall(g_base + kCallers[i].callRva, g_base + kCloseSessionRva,
                                           reinterpret_cast<const void*>(&CloseSessionDetour));
    g_redirected[i] = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Warn("[Partida] No pude vigilar: {}", kCallers[i].who);
    }
  }
  g_boothTried = g_boothTried || hook::Install("Partida", "usar la cabina de fotos", g_base + kUseBoothRva,
                                               kUseBoothExpected, &UseBoothDetour, &g_useBooth);
}

}  // namespace so::leave_watch
