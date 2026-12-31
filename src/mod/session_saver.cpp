#include "mod/session_saver.hpp"

#include "core/byte_patch.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <optional>

namespace so::session_saver {
namespace {

using Clock = std::chrono::steady_clock;

// SaveNow(perfil, objeto, verdadero): lo mismo que pide el juego al cumplir una
// misión. Él solo espera a que se pueda guardar.
constexpr uintptr_t kSaveNowRva = 0x286400;
constexpr uintptr_t kProfileRva = 0x39CE520;
constexpr std::array<uint8_t, 11> kSaveNowExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+8], rbx
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
};
using SaveNowFn = void (*)(void* profile, void* object, bool force);

constexpr auto kInterval = std::chrono::minutes(5);

std::optional<memory::Module> g_exe;
Clock::time_point g_last{};  // Solo se usa en el hilo del juego.
bool g_playing = false;

// De invitado en la partida de otro, o en Chaos Squad.
bool ShouldSave() {
  return game::IsCurrentMode(*g_exe, game::GameMode::Gameplay) &&
         (game::session::IsGuest(g_exe->base) || chaos_session::Active());
}

void Save(const char* why) {
  const uintptr_t address = g_exe->base + kSaveNowRva;
  if (!hook::BytesMatch(address, kSaveNowExpected)) {
    return;
  }
  log::Info("[Guardado] Pido guardar tu personaje (lo que ganaste y gastaste): {}", why);
  reinterpret_cast<SaveNowFn>(address)(reinterpret_cast<void*>(g_exe->base + kProfileRva), nullptr, true);
}

void OnFrame() {
  const auto now = Clock::now();
  if (!ShouldSave()) {
    if (g_playing && game::IsCurrentMode(*g_exe, game::GameMode::Gameplay)) {
      Save("se cortó la conexión con el anfitrión");
    }
    g_playing = false;
    return;
  }
  if (!g_playing) {  // Acaba de entrar: la cuenta empieza ahora.
    g_playing = true;
    g_last = now;
    return;
  }
  if (now - g_last < kInterval) {
    return;
  }
  g_last = now;
  Save("cada 5 minutos");
}

}  // namespace

void Init(const memory::Module& exe) {
  g_exe = exe;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::session_saver
