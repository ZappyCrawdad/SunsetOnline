#include "mod/hud_notice.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/frame_events.hpp"
#include "mod/menu_texts.hpp"

#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>

namespace so::hud_notice {
namespace {

// GetHud(jugador): la interfaz de la partida. La parte de los carteles está dentro.
constexpr uintptr_t kGetHudRva = 0x52B7D0;
constexpr size_t kMessagesOffset = 0x1F8;
// AddRiotSquadNotification(carteles, título, texto)
constexpr uintptr_t kAddNoticeRva = 0x53AED0;

uintptr_t g_base = 0;
std::mutex g_mutex;
std::vector<NoticeFn> g_pending;

bool AnyPending() {
  std::lock_guard lock(g_mutex);
  return !g_pending.empty();
}

void OnFrame() {
  if (!AnyPending() || chaos_lobby::IsOpen() || !game::IsCurrentMode({g_base}, game::GameMode::Gameplay)) {
    return;
  }
  uint8_t* hud = reinterpret_cast<uint8_t* (*)(int)>(g_base + kGetHudRva)(0);
  if (!hud) {
    return;
  }
  std::vector<NoticeFn> ready;
  {
    std::lock_guard lock(g_mutex);
    ready.swap(g_pending);
  }
  for (const NoticeFn& makeNotice : ready) {
    const Notice notice = makeNotice(menu_texts::InSpanish());
    log::Info("[Aviso] {}: {}", notice.title, notice.text);
    reinterpret_cast<void (*)(void*, const char*, const char*)>(g_base + kAddNoticeRva)(
        hud + kMessagesOffset, notice.title.c_str(), notice.text.c_str());
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Show(NoticeFn notice) {
  std::lock_guard lock(g_mutex);
  g_pending.push_back(std::move(notice));
}

}  // namespace so::hud_notice
