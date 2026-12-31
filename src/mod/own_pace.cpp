#include "mod/own_pace.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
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

namespace so::own_pace {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using guest_world::Position;
using player_guard::Matrix;

constexpr float kTogetherDistance = 60.0F;  // Metros. Más cerca que esto, hacen la misión juntos.
// El anfitrión puede moverse en la misma escena que lleva a los dos: durante este rato siguen juntos.
constexpr auto kStillTogether = 5s;
constexpr auto kCheckInterval = 250ms;

// CreateScene(datos, conexión) -> actor. Crea aquí una escena del anfitrión. Quien la llama ya
// cuenta con que pueda no crearse (nullptr).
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
using WarpFn = void (*)(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra);
constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;  // Solo lo tienen los personajes de los jugadores.

uintptr_t g_base = 0;
bool g_sceneHooked = false;
bool g_warpHooked = false;
CreateSceneFn g_createScene = nullptr;

// Solo en el hilo del juego.
bool g_apart = false;
Clock::time_point g_lastTogether{};
Clock::time_point g_nextCheck{};

float Distance(const float* a, const float* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// A cuántos metros está el anfitrión. Por LAN no manda su posición: vale la del jugador más cercano.
std::optional<float> DistanceToHost(const Position& me) {
  if (const auto host = guest_world::HostPosition()) {
    return Distance(me.data(), host->data());
  }
  std::optional<float> nearest;
  const uint32_t myself = game::players::LocalHandle(g_base);
  game::players::ForEach(g_base, [&](uint32_t player, const float* place) {
    if (place && player != myself) {
      nearest = std::min(nearest.value_or(std::numeric_limits<float>::max()), Distance(me.data(), place));
    }
  });
  return nearest;
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;
  const auto me = guest_world::MyPosition();
  const bool guest = me && game::session::IsGuest(g_base) && !game::session::IsChaosSquad(g_base);
  const auto distance = guest ? DistanceToHost(*me) : std::nullopt;
  if (!distance || *distance <= kTogetherDistance) {
    g_lastTogether = now;  // Si no lo sabemos, que todo siga como en el original.
  }
  g_apart = now - g_lastTogether > kStillTogether;
}

// A cuántos metros de aquí es la escena: cuenta su lugar y el de cada personaje que participa.
// Los jugadores no cuentan, porque el juego los mete en la escena estén donde estén.
float DistanceToScene(void* data, const Position& me) {
  float nearest = Distance(me.data(), reinterpret_cast<const float*>(static_cast<const uint8_t*>(data) + kScenePlaceOffset));
  alignas(16) scene_cast::SceneData translated;
  for (auto* actor : scene_cast::ActorsIn(scene_cast::FindCast(data, translated))) {
    if (actor->model && !game::FindComponent(g_base, actor, kWarpProcessorTypeRva)) {
      nearest = std::min(nearest, Distance(me.data(), game::actors::PositionOf(actor)));
    }
  }
  return nearest;
}

void* CreateSceneDetour(void* data, void* connection) {
  const auto me = g_apart && data ? guest_world::MyPosition() : std::nullopt;
  if (me) {
    const float distance = DistanceToScene(data, *me);
    uint32_t file = 0;
    std::memcpy(&file, static_cast<const uint8_t*>(data) + kSceneFileOffset, sizeof(file));
    if (distance > kTogetherDistance) {
      log::Info("[Ritmo] Me salto la escena 0x{:08X} del anfitrión: es a {:.0f} m de aquí", file, distance);
      return nullptr;
    }
    log::Info("[Ritmo] El anfitrión está lejos, pero la escena 0x{:08X} es a {:.0f} m de aquí: la veo", file, distance);
  }
  return g_createScene(data, connection);
}

void RemoteWarp(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra) {
  if (g_apart) {
    log::Info("[Ritmo] Un guion del anfitrión me quería llevar a ({:.0f}, {:.0f}, {:.0f}); estoy lejos, me quedo donde estoy",
              (*where)[12], (*where)[13], (*where)[14]);
    return;
  }
  reinterpret_cast<WarpFn>(g_base + player_guard::kWarpRva)(processor, where, flags, attachedTo, extra);
}

}  // namespace

bool Apart() { return g_apart; }

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_sceneHooked) {
    g_sceneHooked = hook::Install("Ritmo", "escenas que manda el anfitrión", g_base + kCreateSceneRva, kCreateSceneExpected,
                                  &CreateSceneDetour, &g_createScene);
  }
  if (!g_warpHooked) {
    const auto result = hook::RedirectCall(g_base + kRemoteWarpCallRva, g_base + player_guard::kWarpRva,
                                           reinterpret_cast<const void*>(&RemoteWarp));
    g_warpHooked = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Error("[Ritmo] No pude vigilar los teletransportes del anfitrión; las misiones seguirán moviendo a todos");
    }
  }
}

}  // namespace so::own_pace
