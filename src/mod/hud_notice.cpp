#include "mod/hud_notice.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/frame_events.hpp"
#include "mod/menu_texts.hpp"

#include <atomic>
#include <cstddef>

namespace so::hud_notice {
namespace {

// GetHud(jugador): la interfaz de la partida. La parte de los carteles está dentro.
constexpr uintptr_t kGetHudRva = 0x52B7D0;
constexpr size_t kMessagesOffset = 0x1F8;
// AddRiotSquadNotification(carteles, título, texto)
constexpr uintptr_t kAddNoticeRva = 0x53AED0;

uintptr_t g_base = 0;
std::atomic<NoticeFn> g_pending{nullptr};

void OnFrame() {
  if (!g_pending || chaos_lobby::IsOpen() || !game::IsCurrentMode({g_base}, game::GameMode::Gameplay)) {
    return;
  }
  uint8_t* hud = reinterpret_cast<uint8_t* (*)(int)>(g_base + kGetHudRva)(0);
  if (!hud) {
    return;
  }
  const Notice notice = g_pending.exchange(nullptr)(menu_texts::InSpanish());
  log::Info("[Aviso] {}: {}", notice.title, notice.text);
  reinterpret_cast<void (*)(void*, const char*, const char*)>(g_base + kAddNoticeRva)(
      hud + kMessagesOffset, notice.title.c_str(), notice.text.c_str());
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Show(NoticeFn notice) { g_pending = notice; }

}  // namespace so::hud_notice
