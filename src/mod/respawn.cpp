#include "mod/respawn.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/session.hpp"
#include "mod/own_pace.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace so::respawn {
namespace {

using game::actors::Actor;

// FindRespawn(componente del jugador) -> el punto de control donde reaparece, o nullptr si no
// está cargado (entonces el juego reinicia el mundo).
constexpr uintptr_t kFindRespawnCallRva = 0x4B484C;
constexpr uintptr_t kFindRespawnRva = 0x4B4680;
using FindRespawnFn = Actor* (*)(void* component);
constexpr size_t kComponentActorOffset = 0x08;

// Todos los puntos de control de la ciudad. Es una tabla por número: una casilla con 0 está vacía.
constexpr uintptr_t kCheckpointTableRva = 0x3ADEF80 + 0x17400;
struct Checkpoint {
  float place[4];
  uint8_t unknown0[0x08];
  uint64_t fileId;
  uint8_t unknown1[0x20];
};
static_assert(sizeof(Checkpoint) == 0x40 && offsetof(Checkpoint, fileId) == 0x18);
struct CheckpointTable {
  const Checkpoint* records;
  uint8_t unknown0[0x08];
  const uint32_t* ids;
  const int32_t* slots;
  uint8_t unknown1[0x04];
  uint32_t size;
};
static_assert(offsetof(CheckpointTable, ids) == 0x10 && offsetof(CheckpointTable, size) == 0x24);
constexpr uint32_t kMaxTableSize = 0x10000;  // Más que esto no sería la tabla.

uintptr_t g_base = 0;
bool g_hooked = false;

struct Nearest {
  Actor* actor = nullptr;
  float distance = std::numeric_limits<float>::max();
};

Nearest FindNearestLoaded(const float* from) {
  Nearest best;
  const float height = std::max(from[1], 0.0F);  // Quien cayó del mapa murió muy abajo: contamos desde la calle.
  const auto& table = *reinterpret_cast<const CheckpointTable*>(g_base + kCheckpointTableRva);
  if (!table.records || !table.ids || !table.slots || table.size > kMaxTableSize) {
    return best;
  }
  for (uint32_t i = 0; i < table.size; ++i) {
    if (table.ids[i] == 0) {
      continue;
    }
    const Checkpoint& checkpoint = table.records[table.slots[i]];
    const float distance = std::hypot(checkpoint.place[0] - from[0], checkpoint.place[1] - height, checkpoint.place[2] - from[2]);
    if (distance >= best.distance) {
      continue;
    }
    Actor* actor = game::actors::FindByFileId(g_base, checkpoint.fileId);
    if (actor && actor->model) {
      best = {actor, distance};
    }
  }
  return best;
}

Actor* FindRespawn(void* component) {
  Actor* chosen = reinterpret_cast<FindRespawnFn>(g_base + kFindRespawnRva)(component);
  const bool keep = chosen && !own_pace::Apart();
  if (keep || game::session::PlayingAlone(g_base) || game::session::IsChaosSquad(g_base)) {
    return chosen;
  }
  const auto* hero = *reinterpret_cast<const Actor* const*>(static_cast<const uint8_t*>(component) + kComponentActorOffset);
  const Nearest nearest = hero && hero->model ? FindNearestLoaded(game::actors::PositionOf(hero)) : Nearest{};
  if (!nearest.actor) {
    log::Warn("[Reaparecer] No hay ningún punto de control cargado; decide el juego");
    return chosen;
  }
  const float* place = game::actors::PositionOf(nearest.actor);
  log::Info("[Reaparecer] En el punto de control más cercano: ({:.0f}, {:.0f}, {:.0f}), a {:.0f} m | el del juego {}", place[0],
            place[1], place[2], nearest.distance, chosen ? "está junto al anfitrión" : "no está cargado");
  return nearest.actor;
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  if (g_hooked) {
    return;
  }
  const auto result = hook::RedirectCall(g_base + kFindRespawnCallRva, g_base + kFindRespawnRva,
                                         reinterpret_cast<const void*>(&FindRespawn));
  g_hooked = result != hook::CallHookResult::NotReady;
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Reaparecer] No pude cambiar dónde se reaparece; será junto al anfitrión");
  }
}

}  // namespace so::respawn
