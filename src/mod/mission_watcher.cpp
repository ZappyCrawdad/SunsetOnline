#include "mod/mission_watcher.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"

#include <algorithm>
#include <string>

namespace so {
namespace {

using namespace game::missions;

const char* StateName(State state) {
  switch (state) {
    case State::NotStarted: return "sin empezar";
    case State::Active:     return "en curso";
    case State::Completed:  return "completada";
  }
  return "?";
}

}  // namespace

void MissionWatcher::Tick() {
  if (!game::IsCurrentMode(exe_, game::GameMode::Gameplay)) {
    last_ = {};  // Al volver a entrar, lista completa otra vez.
    return;
  }
  Snapshot now = Read(exe_);
  if (now.missions.empty() || now == last_) {
    return;
  }
  // Otra lista (al entrar o al unirse a alguien): la escribimos entera.
  if (now.usingOwnStates != last_.usingOwnStates || now.missions.size() != last_.missions.size()) {
    ReportAll(now);
  } else {
    ReportChanges(now);
  }
  last_ = std::move(now);
}

void MissionWatcher::ReportAll(const Snapshot& now) const {
  const auto completed = std::ranges::count(now.missions, State::Completed, &Mission::state);
  std::string active;
  for (const Mission& mission : now.missions) {
    if (mission.state == State::Active && !IsCollectible(mission)) {
      active += (active.empty() ? "" : ", ") + mission.name;
    }
  }
  log::Info("[Misiones] Estados {}: {} de {} completadas | en curso: {}",
            now.usingOwnStates ? "de esta PC" : "recibidos del anfitrión", completed, now.missions.size(),
            active.empty() ? "ninguna" : active);
}

void MissionWatcher::ReportChanges(const Snapshot& now) const {
  for (size_t i = 0; i < now.missions.size(); ++i) {
    const Mission& mission = now.missions[i];
    if (mission.state != last_.missions[i].state) {
      log::Info("[Misiones] {}: {} -> {}", mission.name, StateName(last_.missions[i].state), StateName(mission.state));
    }
  }
}

}  // namespace so
