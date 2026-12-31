#include "mod/group_wait.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/hud_notice.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/steam_lobby.hpp"

#include <chrono>

namespace so::group_wait {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using hud_notice::Notice;

constexpr auto kCheckInterval = 500ms;
constexpr auto kRepeat = 75s;

uintptr_t g_base = 0;

// Solo en el hilo del juego.
bool g_lobbyWasOpen = false;
bool g_waiting = false;
Clock::time_point g_nextCheck{};
Clock::time_point g_nextNotice{};

bool InGroup() { return steam_lobby::InHostsLobby() || !steam_lobby::OtherMembers().empty(); }

bool Playing() {
  return chaos_session::Starting() || chaos_session::Active() || game::session::IsChaosSquad(g_base);
}

Notice GuestNotice(bool spanish) {
  return spanish ? Notice{"Pelotón Caos", "Sigues en el grupo. Esperando a que el anfitrión empiece."}
                 : Notice{"Chaos Squad", "You are still in the group. Waiting for the host to start."};
}

Notice HostNotice(bool spanish) {
  return spanish ? Notice{"Pelotón Caos", "Tu grupo te espera. Empieza desde Pausa > Pelotón Caos."}
                 : Notice{"Chaos Squad", "Your group is waiting. Start from Pause > Chaos Squad."};
}

Notice StartingNotice(bool spanish) {
  return spanish ? Notice{"Pelotón Caos", "El anfitrión ya empezó. Entrando a la partida..."}
                 : Notice{"Chaos Squad", "The host has started. Joining the match..."};
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;
  if (chaos_lobby::IsOpen()) {
    g_lobbyWasOpen = true;
    g_waiting = false;
    return;
  }
  if (g_lobbyWasOpen) {
    g_lobbyWasOpen = false;
    g_waiting = !chaos_lobby::ClosedToPlay() && InGroup();
    g_nextNotice = now;
  }
  if (!g_waiting) {
    return;
  }
  if (Playing() || !InGroup()) {
    g_waiting = false;
    return;
  }
  if (!game::IsCurrentMode({g_base}, game::GameMode::Gameplay)) {
    return;
  }
  const bool guest = steam_lobby::InHostsLobby();
  if (guest && steam_lobby::HostChaosStage() == steam_lobby::HostStage::Playing && game::session::PlayingAlone(g_base)) {
    log::Info("[Grupo] El anfitrión empezó Pelotón Caos; entro yo también");
    hud_notice::Show(&StartingNotice);
    RequestJoin();
    g_waiting = false;
  } else if (now >= g_nextNotice) {
    g_nextNotice = now + kRepeat;
    hud_notice::Show(guest ? &GuestNotice : &HostNotice);
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::group_wait
