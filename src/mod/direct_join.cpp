#include "mod/direct_join.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/lobby.hpp"
#include "game/saves.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/lan_host.hpp"
#include "mod/lan_role.hpp"
#include "mod/room_finder.hpp"

#include <atomic>
#include <chrono>

namespace so::direct_join {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr auto kPreparePatience = 10s;  // Aún se guarda la partida que acabamos de dejar.
constexpr auto kSearchPatience = 4s;  // La búsqueda del juego dura unos 2,5 s.
constexpr auto kJoinPatience = 12s;   // Para que el juego se conecte y empiece a cargar.

enum class Step { Idle, Preparing, Searching, Joining };

memory::Module g_exe{};
std::atomic<Step> g_step{Step::Idle};  // Lo demás solo se usa en el hilo del juego.
Clock::time_point g_stepSince{};
bool g_characterRead = false;  // Ya estuvimos en una partida: el personaje sigue en memoria.
bool g_failed = false;         // No funcionó: toca el camino largo.

void Enter(Step step) {
  g_step = step;
  g_stepSince = Clock::now();
}

void GiveUp(const char* why) {
  log::Warn("[Directo] {}; entro primero a tu partida", why);
  g_failed = true;
  Enter(Step::Idle);
  RequestJoin();  // Al entrar en ella, pasará a la del anfitrión.
}

bool MenuReady() {
  return !RehostPending() && game::session::InGame(g_exe.base) && !game::saves::Busy(g_exe.base) &&
         game::lobby::IsWaiting(reinterpret_cast<void*>(g_exe.base + game::lobby::kRva));
}

void OnFrame() {
  if (game::IsCurrentMode(g_exe, game::GameMode::Gameplay)) {
    g_characterRead = true;
    g_failed = false;
    g_step = Step::Idle;
    return;
  }
  const auto waited = Clock::now() - g_stepSince;
  if (g_step == Step::Preparing) {
    if (MenuReady()) {
      if (room_finder::Start(g_exe)) {
        Enter(Step::Searching);
      } else {
        GiveUp("No pude buscar la partida del anfitrión");
      }
    } else if (waited > kPreparePatience) {
      GiveUp("El menú principal no termina de prepararse");
    }
  } else if (g_step == Step::Searching) {
    if (room_finder::FirstRoom()) {
      log::Info("[Directo] Encontré la partida del anfitrión; me uno sin cargar antes la mía");
      Enter(Step::Joining);
      CancelJoin();
      JoinFoundRoomFromMenu();
    } else if (room_finder::Finished() || waited > kSearchPatience) {
      GiveUp("No encontré la partida del anfitrión");
    }
  } else if (g_step == Step::Joining && waited > kJoinPatience && game::IsCurrentMode(g_exe, game::GameMode::Lobby)) {
    GiveUp("No pude entrar directo");
  }
}

}  // namespace

void Init(const memory::Module& exe) {
  g_exe = exe;
  frame_events::Subscribe(&OnFrame);
}

bool Follow() {
  if (Active()) {
    return true;
  }
  if (!g_characterRead || g_failed || !JoinsFromGameplay(lan_role::Current())) {
    return false;
  }
  chaos_session::CancelRequest();
  Enter(Step::Preparing);
  return true;
}

bool Active() { return g_step != Step::Idle; }

}  // namespace so::direct_join
