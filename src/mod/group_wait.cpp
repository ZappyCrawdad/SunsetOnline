#include "mod/group_wait.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/scaleform.hpp"
#include "game/session.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_exit.hpp"
#include "mod/hud_notice.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/menu_texts.hpp"
#include "mod/steam_lobby.hpp"

#include <atomic>
#include <chrono>

namespace so::group_wait {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using hud_notice::Notice;
using steam_lobby::HostStage;

// UpdateSearching(letrero): en cada fotograma enseña o quita "Buscando partida de Pelotón Caos".
constexpr uintptr_t kUpdateSignCallRva = 0x52DD87;
constexpr uintptr_t kUpdateSignRva = 0x533500;
constexpr const char* kSignTextKey = "CS_LOBBY_SEARCHING";
constexpr const char* kShowSign = "ShowRiotSearching";
struct Sign {
  void* hud;
  bool shown;
};

constexpr auto kCheckInterval = 500ms;
constexpr auto kSignVisible = 4s;
constexpr auto kSignCycle = 7s;

uintptr_t g_base = 0;
bool g_signReady = false;
std::atomic<bool> g_waiting{false};

// Solo en el hilo del juego.
bool g_lobbyWasOpen = false;
bool g_leavingOwnGame = false;
Clock::time_point g_nextCheck{};

bool InGroup() { return steam_lobby::InHostsLobby() || !steam_lobby::OtherMembers().empty(); }

bool Playing() {
  return chaos_session::Starting() || chaos_session::Active() || game::session::IsChaosSquad(g_base);
}

std::string SignText(bool spanish) { return spanish ? "PELOTÓN CAOS\nEN ESPERA" : "CHAOS SQUAD\nWAITING"; }

Notice StartingNotice(bool spanish) {
  return spanish ? Notice{"Pelotón Caos", "El anfitrión ya empezó. Entrando a la partida..."}
                 : Notice{"Chaos Squad", "The host has started. Joining the match..."};
}

bool TimeToShow() { return Clock::now().time_since_epoch() % kSignCycle < kSignVisible; }

void UpdateSignDetour(Sign* sign) {
  if (!g_waiting || !TimeToShow()) {
    reinterpret_cast<void (*)(Sign*)>(g_base + kUpdateSignRva)(sign);  // Sin búsqueda, el juego lo quita.
    return;
  }
  if (!sign->shown) {
    sign->shown = true;
    reinterpret_cast<game::scaleform::CallScreenFn>(g_base + game::scaleform::kCallScreenRva)(
        sign->hud, kShowSign, nullptr, 0, nullptr, 0, 0, nullptr);
  }
}

// Aceptó una invitación en plena partida propia. Ya hay a dónde ir: salimos al menú principal, y
// desde ahí steam_lobby y title_menu lo llevan con el anfitrión.
void LeaveOwnGame() {
  if (chaos_lobby::IsOpen()) {
    chaos_lobby::Close();
    return;  // Salimos cuando termine de cerrarse.
  }
  if (g_leavingOwnGame || !game::IsCurrentMode({g_base}, game::GameMode::Gameplay) ||
      !game::session::PlayingAlone(g_base)) {
    return;
  }
  log::Info("[Grupo] El anfitrión ya está jugando; dejo tu partida para entrar con él");
  g_leavingOwnGame = true;
  guest_exit::RequestMainMenu();
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;

  const HostStage host = steam_lobby::HostChaosStage();
  if (steam_lobby::WaitingInOwnGame()) {
    g_lobbyWasOpen = false;
    if (host == HostStage::Playing || host == HostStage::Campaign) {
      g_waiting = false;
      LeaveOwnGame();
    } else {
      g_waiting = true;
    }
    return;
  }
  g_leavingOwnGame = false;

  if (chaos_lobby::IsOpen()) {
    g_lobbyWasOpen = true;
    g_waiting = false;
    return;
  }
  if (g_lobbyWasOpen) {
    g_lobbyWasOpen = false;
    g_waiting = !chaos_lobby::ClosedToPlay() && (InGroup() || steam_lobby::InvitedToChaos());
  }
  if (!g_waiting) {
    return;
  }
  if (Playing() || !(InGroup() || steam_lobby::InvitedToChaos())) {
    g_waiting = false;
    return;
  }
  if (steam_lobby::InHostsLobby() && host == HostStage::Playing &&
      game::IsCurrentMode({g_base}, game::GameMode::Gameplay) && game::session::PlayingAlone(g_base)) {
    log::Info("[Grupo] El anfitrión empezó Pelotón Caos; entro yo también");
    hud_notice::Show(&StartingNotice);
    RequestJoin();
    g_waiting = false;
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  menu_texts::Register(kSignTextKey, &SignText);
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (g_signReady) {
    return;
  }
  switch (hook::RedirectCall(g_base + kUpdateSignCallRva, g_base + kUpdateSignRva,
                             reinterpret_cast<const void*>(&UpdateSignDetour))) {
    case hook::CallHookResult::NotReady:
      return;
    case hook::CallHookResult::Installed:
      log::Info("[Grupo] Letrero de espera listo");
      break;
    case hook::CallHookResult::Failed:
      log::Error("[Grupo] No pude preparar el letrero de espera");
      break;
  }
  g_signReady = true;
}

bool Waiting() { return g_waiting; }

}  // namespace so::group_wait
