#include "mod/return_place.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/fast_travel.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"
#include "mod/own_pace.hpp"

#include <chrono>
#include <cmath>
#include <optional>

namespace so::return_place {
namespace {

using Clock = std::chrono::steady_clock;
using guest_world::Position;

// Al empezar una carga los personajes ya no están: vale el último lugar visto hace menos de esto.
constexpr auto kFresh = std::chrono::seconds(3);

struct Seen {
  Position place;
  Clock::time_point when;
};

uintptr_t g_base = 0;
// Solo en el hilo del juego.
std::optional<Seen> g_away;         // Dónde andaba este jugador, lejos de los demás.
std::optional<Position> g_goBack;  // La ciudad se está recargando: a dónde volver después.

bool InStoryGroup() { return !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base); }

// Un invitado lejos nunca se mueve. El anfitrión sí, si la misión era suya: va al punto de control.
bool OnMyOwn() { return own_pace::Apart() || (own_pace::Far() && game::session::IsGuest(g_base)); }

void WhilePlaying() {
  const auto me = guest_world::MyPosition();
  if (!me) {
    return;  // Todavía no hay personaje, o ya no.
  }
  if (g_goBack) {
    const Position to = *g_goBack;
    g_goBack.reset();
    if (InStoryGroup() && std::hypot(to[0] - (*me)[0], to[1] - (*me)[1], to[2] - (*me)[2]) > own_pace::kTogetherDistance) {
      log::Info("[Volver] La ciudad se recargó por la misión de otro; vuelvo a donde estaba: ({:.0f}, {:.0f}, {:.0f})", to[0], to[1],
                to[2]);
      fast_travel::GoTo(to);
    }
  } else if (InStoryGroup() && OnMyOwn()) {
    g_away = Seen{*me, Clock::now()};
  }
}

void OnFrame() {
  const memory::Module exe{g_base};
  if (game::IsCurrentMode(exe, game::GameMode::Gameplay)) {
    WhilePlaying();
  } else if (game::IsCurrentMode(exe, game::GameMode::Loading)) {
    if (g_away && Clock::now() - g_away->when < kFresh) {
      g_goBack = g_away->place;
    }
    g_away.reset();
  } else {
    g_away.reset();  // Salió de la partida.
    g_goBack.reset();
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::return_place
