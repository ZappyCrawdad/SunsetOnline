#include "mod/own_pace.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/challenge_loading.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"
#include "mod/player_guard.hpp"
#include "mod/scene_cast.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

namespace so::own_pace {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using guest_world::Position;
using player_guard::Matrix;

// Uno puede moverse antes que el otro en la misma escena: durante este rato siguen juntos.
constexpr auto kStillTogether = 5s;
constexpr auto kCheckInterval = 250ms;

// CreateScene(datos, conexión) -> actor. Crea aquí una escena. En un invitado, quien la llama ya
// cuenta con que pueda no crearse (nullptr); en el anfitrión, la misión la espera.
constexpr uintptr_t kCreateSceneRva = 0x624920;
constexpr std::array<uint8_t, 15> kCreateSceneExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using CreateSceneFn = void* (*)(void* data, void* connection);
constexpr size_t kSceneFileOffset = 0x10;
constexpr size_t kScenePlaceOffset = 0x28;

// Donde esta PC cumple un teletransporte que le mandó el anfitrión.
constexpr uintptr_t kRemoteWarpCallRva = 0x4B0689;
// Lo mismo cuando esta PC es la anfitriona: el guion mueve a su propio personaje.
constexpr uintptr_t kOwnWarpCallRva = 0x4B0980;
using WarpFn = void (*)(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra);
constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;  // Solo lo tienen los personajes de los jugadores.

uintptr_t g_base = 0;
bool g_sceneHooked = false;
bool g_remoteWarpHooked = false;
bool g_ownWarpHooked = false;
CreateSceneFn g_createScene = nullptr;

// Solo en el hilo del juego.
bool g_far = false;     // Lejos de los demás desde hace un rato.
bool g_theirs = false;  // La misión en marcha es de otro.
uint32_t g_missionHero = 0;
Clock::time_point g_lastTogether{};
Clock::time_point g_nextCheck{};

float Distance(const float* a, const float* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

struct Nearest {
  float distance = std::numeric_limits<float>::max();
  uint32_t player = 0;  // 0 = el anfitrión, si solo sabemos su posición.
};

// Mide desde cada uno de los demás jugadores y devuelve el más cercano.
template <class Measure>
Nearest NearestOther(Measure measure) {
  Nearest nearest;
  if (const auto host = guest_world::HostPosition()) {
    nearest.distance = measure(host->data());
  }
  const uint32_t myself = game::players::LocalHandle(g_base);
  game::players::ForEach(g_base, [&](uint32_t player, const float* place) {
    if (place && player != myself) {
      if (const float distance = measure(place); distance < nearest.distance) {
        nearest = {distance, player};
      }
    }
  });
  return nearest;
}

// A cuántos metros está el resto. A un invitado le importa sobre todo el anfitrión.
float DistanceToOthers(const Position& me, bool guest) {
  if (const auto host = guest ? guest_world::HostPosition() : std::nullopt) {
    return Distance(me.data(), host->data());
  }
  return NearestOther([&](const float* place) { return Distance(me.data(), place); }).distance;
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;
  const auto me = guest_world::MyPosition();
  const bool inStory = me && !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base);
  const bool guest = inStory && game::session::IsGuest(g_base);
  const float distance = inStory ? DistanceToOthers(*me, guest) : std::numeric_limits<float>::max();
  // Si no sabemos dónde están los demás, que todo siga como en el original.
  if (distance == std::numeric_limits<float>::max() || distance <= kTogetherDistance) {
    g_lastTogether = now;
  }
  g_far = now - g_lastTogether > kStillTogether;
  if (!g_far) {
    g_theirs = guest;  // Mientras no haya una escena que lo aclare, la misión es del anfitrión.
    g_missionHero = 0;
  }
}

// Los lugares de una escena: el suyo y el de cada personaje que participa. Los jugadores no
// cuentan, porque el juego los mete en la escena estén donde estén.
std::vector<const float*> PlacesOf(void* data) {
  std::vector<const float*> places{reinterpret_cast<const float*>(static_cast<const uint8_t*>(data) + kScenePlaceOffset)};
  alignas(16) scene_cast::SceneData translated;
  for (auto* actor : scene_cast::ActorsIn(scene_cast::FindCast(data, translated))) {
    if (actor->model && !game::FindComponent(g_base, actor, kWarpProcessorTypeRva)) {
      places.push_back(game::actors::PositionOf(actor));
    }
  }
  return places;
}

float DistanceTo(const std::vector<const float*>& places, const float* from) {
  float nearest = std::numeric_limits<float>::max();
  for (const float* place : places) {
    nearest = std::min(nearest, Distance(place, from));
  }
  return nearest;
}

uint32_t HeroOf(uint32_t player) {
  auto* hero = static_cast<const game::actors::Actor*>(game::players::ActorOf(g_base, player));
  return hero ? game::actors::RefOf(hero) : 0;
}

// Decide de quién es la misión según quién está cerca de la escena que empieza.
void FindOwner(void* data, const Position& me) {
  const auto places = PlacesOf(data);
  const float mine = DistanceTo(places, me.data());
  const Nearest other = NearestOther([&](const float* place) { return DistanceTo(places, place); });
  if (mine <= kTogetherDistance) {
    g_theirs = false;
  } else if (other.distance <= kTogetherDistance) {
    g_theirs = true;
    g_missionHero = HeroOf(other.player);
  }  // Si no hay nadie cerca, la misión sigue siendo de quien era.
  uint32_t file = 0;
  std::memcpy(&file, static_cast<const uint8_t*>(data) + kSceneFileOffset, sizeof(file));
  log::Info("[Ritmo] La escena 0x{:08X} es a {:.0f} m de aquí y a {:.0f} m del otro jugador más cercano: {}", file, mine,
            other.distance, g_theirs ? "es suya, no participo" : "participo");
}

void* CreateSceneDetour(void* data, void* connection) {
  if (const auto me = g_far && data ? guest_world::MyPosition() : std::nullopt) {
    FindOwner(data, *me);
    if (g_theirs && !game::session::IsHost(g_base)) {
      return nullptr;
    }
  }
  return g_createScene(data, connection);
}

void ScriptWarp(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra) {
  if (Apart()) {
    log::Info("[Ritmo] La misión de otro jugador me quería llevar a ({:.0f}, {:.0f}, {:.0f}); estoy lejos, me quedo donde estoy",
              (*where)[12], (*where)[13], (*where)[14]);
    return;
  }
  reinterpret_cast<WarpFn>(g_base + player_guard::kWarpRva)(processor, where, flags, attachedTo, extra);
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool HookWarp(uintptr_t call) {
  const auto result =
      hook::RedirectCall(g_base + call, g_base + player_guard::kWarpRva, reinterpret_cast<const void*>(&ScriptWarp));
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Ritmo] No pude vigilar los teletransportes de las misiones (+0x{:X}); seguirán moviendo a todos", call);
  }
  return result != hook::CallHookResult::NotReady;
}

}  // namespace

bool Far() { return g_far; }

// Lo que pase durante un desafío de este jugador (el viaje al inicio, su escena) sí es suyo.
bool Apart() { return g_far && g_theirs && !challenge_loading::PlayingHere(); }

uint32_t MissionHero() { return Apart() ? g_missionHero : 0; }

void OnMissionStartHere() { g_theirs = false; }

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_sceneHooked) {
    g_sceneHooked = hook::Install("Ritmo", "empezar una escena", g_base + kCreateSceneRva, kCreateSceneExpected,
                                  &CreateSceneDetour, &g_createScene);
  }
  g_remoteWarpHooked = g_remoteWarpHooked || HookWarp(kRemoteWarpCallRva);
  g_ownWarpHooked = g_ownWarpHooked || HookWarp(kOwnWarpCallRva);
}

}  // namespace so::own_pace
