#include "mod/fast_travel.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/game_info.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/player_guard.hpp"

#include <array>
#include <chrono>
#include <cstring>
#include <optional>

namespace so::fast_travel {
namespace {

using Clock = std::chrono::steady_clock;
using player_guard::Matrix;

// RequestFastTravel(componente del personaje, &destino, confirmado): lo llama el
// mapa al elegir un punto. Comprueba si se puede viajar y apunta la petición en
// el componente; el personaje la recoge después y hace recargar la ciudad.
constexpr uintptr_t kRequestRva = 0x466C40;
constexpr std::array<uint8_t, 15> kRequestExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using RequestFn = bool (*)(void* component, const uint32_t* pointHandle, bool confirmed);
constexpr size_t kPendingOffset = 0xF4;      // uint16: hay petición (byte 0) y confirmada (byte 1).
constexpr size_t kPendingPointOffset = 0xF8;  // uint32: el destino.
constexpr size_t kComponentActorOffset = 0x08;

// Del punto de viaje rápido a su punto de control, y de ahí a la posición.
constexpr uintptr_t kResolveActorRva = 0x17EE710;      // (&identificador) -> actor
constexpr uintptr_t kFastTravelPointTypeRva = 0x3C46180;
constexpr size_t kPointCheckpointOffset = 0x50;
constexpr uintptr_t kGetWorldStateRva = 0x125EB90;
constexpr size_t kWorldCheckpointTableOffset = 0x17400;
constexpr uintptr_t kFindCheckpointRva = 0x287440;     // (tabla, número) -> float[3]

constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;
constexpr uint8_t kWarpWithLoadingScreen = 0x80;  // Espera a que cargue el destino.
constexpr float kArrivalHeight = 0.3F;            // Un poco por encima del suelo.
constexpr auto kDelay = std::chrono::milliseconds(300);  // Para que el mapa se cierre antes.

struct Trip {
  uint32_t heroId;
  std::array<float, 3> to;
  Clock::time_point when;
};

std::optional<memory::Module> g_exe;
bool g_hooked = false;
RequestFn g_original = nullptr;
std::optional<Trip> g_trip;  // Solo se usa en el hilo del juego.

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exe->base + rva);
}

void* ResolveActor(const uint32_t* handle) { return GameFunction<void* (*)(const uint32_t*)>(kResolveActorRva)(handle); }

// El identificador de un actor, armado igual que lo hace el juego.
uint32_t ActorId(void* actor) {
  return (Field<uint32_t>(actor, 0x0C) & 0xFFFFF) | ((Field<uint16_t>(actor, 0x10) & 0x7FFU) << 20);
}

// Dónde se aparece al viajar a ese punto, o nullptr si no se sabe.
const float* Destination(const uint32_t* pointHandle) {
  void* actor = ResolveActor(pointHandle);
  void* point = actor ? game::FindComponent(g_exe->base, actor, kFastTravelPointTypeRva) : nullptr;
  auto* world = GameFunction<uint8_t* (*)()>(kGetWorldStateRva)();
  if (!point || !world) {
    return nullptr;
  }
  return GameFunction<const float* (*)(void*, uint32_t)>(kFindCheckpointRva)(world + kWorldCheckpointTableOffset,
                                                                             Field<uint32_t>(point, kPointCheckpointOffset));
}

bool RequestDetour(void* component, const uint32_t* pointHandle, bool confirmed) {
  const uint32_t handle = *pointHandle;
  if (!g_original(component, pointHandle, confirmed)) {
    return false;
  }
  if (game::session::PlayingAlone(g_exe->base)) {
    return true;
  }
  const float* to = Destination(&handle);
  if (!to) {
    log::Warn("[Viaje] No encontré el destino 0x{:X}; viaja como siempre (recarga para todos)", handle);
    return true;
  }
  // Retiramos la petición: así el juego no recarga la ciudad de los demás.
  Field<uint16_t>(component, kPendingOffset) = 0;
  Field<uint32_t>(component, kPendingPointOffset) = 0;
  g_trip = Trip{ActorId(Field<void*>(component, kComponentActorOffset)), {to[0], to[1], to[2]}, Clock::now() + kDelay};
  log::Info("[Viaje] Viaje rápido solo para este jugador, a ({:.1f}, {:.1f}, {:.1f})", to[0], to[1], to[2]);
  return true;
}

void Travel(const Trip& trip) {
  void* hero = ResolveActor(&trip.heroId);
  const auto* current = hero ? Field<const float*>(hero, 0) : nullptr;  // Lo primero del actor es su matriz.
  void* processor = current ? game::FindComponent(g_exe->base, hero, kWarpProcessorTypeRva) : nullptr;
  if (!processor) {
    log::Warn("[Viaje] El personaje ya no está; cancelo el viaje");
    return;
  }
  alignas(16) Matrix where;
  std::memcpy(where.data(), current, sizeof(where));  // Conserva hacia dónde mira.
  where[12] = trip.to[0];
  where[13] = trip.to[1] + kArrivalHeight;
  where[14] = trip.to[2];
  GameFunction<void (*)(void*, const Matrix*, uint8_t, void*, uint32_t)>(player_guard::kWarpRva)(
      processor, &where, kWarpWithLoadingScreen, nullptr, 0);
  if (chaos_session::Active()) {
    player_guard::OnSpawn(where);  // Para que no crea que se cayó del mapa.
  }
}

void OnFrame() {
  if (!g_trip) {
    return;
  }
  if (!game::IsCurrentMode(*g_exe, game::GameMode::Gameplay)) {
    g_trip.reset();  // Salió de la partida o cargó otra cosa.
    return;
  }
  if (Clock::now() < g_trip->when) {
    return;
  }
  const Trip trip = *g_trip;
  g_trip.reset();
  Travel(trip);
}

}  // namespace

void Init(const memory::Module& exe) {
  g_exe = exe;
  frame_events::Subscribe(&OnFrame);
}

void GoTo(const std::array<float, 3>& place) {
  const uintptr_t base = g_exe->base;
  if (const auto* hero = static_cast<const game::actors::Actor*>(game::players::ActorOf(base, game::players::LocalHandle(base)))) {
    g_trip = Trip{game::actors::RefOf(hero), place, Clock::now() + kDelay};
  }
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Viaje", "viaje rápido", g_exe->base + kRequestRva, kRequestExpected, &RequestDetour, &g_original);
  }
}

}  // namespace so::fast_travel
