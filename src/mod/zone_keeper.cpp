#include "mod/zone_keeper.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace so::zone_keeper {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace actors = game::actors;
using actors::Actor;

// Elige qué zonas de la ciudad deben estar cargadas: (cargador, zonas elegidas, distancias, centro).
// Solo pide las distancias quien de verdad carga y descarga; los demás solo preguntan.
constexpr uintptr_t kChooseZonesRva = 0x125E950;
constexpr std::array<uint8_t, 15> kChooseZonesExpected{
    0x40, 0x53, 0x55, 0x57,  // push rbx / rbp / rdi
    0x41, 0x54, 0x41, 0x55,  // push r12 / r13
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x4D, 0x8B, 0xE1,        // mov r12, r9
};
using ChooseZonesFn = bool (*)(void* loader, uint32_t* wanted, float* distances, const float* center);

constexpr uintptr_t kGetGameTypeRva = 0x12AA140;
constexpr int kGameTypeChaosSquad = 1;

constexpr uintptr_t kLoaderRva = 0x3ADEF80;
constexpr size_t kLoaderStepOffset = 0x1833C;
constexpr uint32_t kLoaderInWorld = 19;
constexpr size_t kZoneMapOffset = 0x18088;
constexpr size_t kLoadedZonesOffset = 0x18094;  // Las que ya tiene, una marca por zona.

// ZoneAt(mapa, posición): la zona más cercana a ese punto, o nullptr.
constexpr uintptr_t kZoneAtRva = 0x1258F90;
constexpr size_t kMapZonesOffset = 0x50;
constexpr size_t kMapZoneCountOffset = 0x58;

struct CityZone {
  uint8_t unknown0[0x66];
  uint8_t flags;
  uint8_t state;
};
static_assert(sizeof(CityZone) == 0x68);
constexpr uint8_t kZoneUsable = 3;  // Los dos bits puestos: esta versión de la ciudad la usa.
constexpr uint8_t kZoneLoaded = 5;

constexpr uintptr_t kAllyBotTypeRva = 0x3D58F20;

// OpenUnitSwitch: pasa a un personaje de una zona a otra mientras camina. No lo hace en la
// frontera, sino ya bien dentro de la nueva y si está cargada: hasta entonces, si la vieja
// se descarga, el personaje se borra con ella. Por eso hay que cuidar las dos.
constexpr uintptr_t kZoneSwitchTypeRva = 0x42032C0;
constexpr size_t kSwitchZoneOffset = 0x48;

// Los actores creados durante la partida: una lista corta con su hueco en la tabla.
constexpr uintptr_t kCreatedListRva = 0x4278FF0;
constexpr uintptr_t kCreatedCountRva = 0x4278FF8;

constexpr size_t kActorNameOffset = 0x98;
constexpr size_t kActorNameSize = 64;

constexpr int kMaxZones = 1024;
constexpr int kMaxAllyZones = 4;
constexpr float kLookAhead = 40.0F;  // Metros. Lo que tiene cerca se carga antes de que llegue.
constexpr auto kFindInterval = 500ms;

// Una marca por zona. El juego las guarda en este orden: la zona 0 está en la última casilla.
constexpr size_t WordOf(int zone) { return static_cast<size_t>(kMaxZones - 1 - zone) / 32; }
constexpr uint32_t BitOf(int zone) { return 1U << (zone & 31); }
using ZoneSet = std::array<std::atomic<uint32_t>, kMaxZones / 32>;

// Al morir, el juego reaparece en el último punto de control. Si la zona de ese punto no está
// cargada no lo encuentra, y entonces reinicia el mundo entero: Restart(cargador, punto, bandera).
constexpr uintptr_t kRestartCallRva = 0x4B4896;  // La llamada que hace al reaparecer.
constexpr uintptr_t kRestartRva = 0x1260AA0;
using RestartFn = bool (*)(void* loader, uint32_t checkpoint, uint8_t flag);

struct RespawnPoint {
  uint32_t region;
  uint32_t checkpoint;
};
constexpr uintptr_t kRespawnPointRva = 0x286590;  // (lista, 0) -> RespawnPoint*
constexpr uintptr_t kRespawnListRva = 0x39CE520;
constexpr size_t kCheckpointTableOffset = 0x17400;
constexpr uintptr_t kFindCheckpointRva = 0x287440;  // (tabla, punto) -> posición, o nullptr.

// El juego tiene sitio para 151552 objetos en total. Con las 7 u 8 zonas que carga un jugador
// solo usa el 60 %. Con 19 se llenó: los objetos nuevos no se crearon y el juego se cerró.
constexpr uintptr_t kObjectLimitRva = 0x4278760;
constexpr uintptr_t kObjectCountRva = 0x4278764;
constexpr uint64_t kMaxObjectPercent = 80;  // A partir de aquí no se cargan más zonas para los invitados.
constexpr int kMaxTotalZones = 12;
constexpr int kMinGuestZones = 2;  // Aunque el anfitrión ya use muchas: la que pisa el invitado y otra.

// Las que ya están cargadas cuentan como un poco más cercanas, para no cambiarlas sin parar.
constexpr float kLoadedPreference = 0.7F;

struct Ally {
  uint32_t ref;
  std::string name;
  guest_world::Position place;
  int ownerZone;  // A la que pertenece: si se descarga, lo borra.
  int zone;       // La que tiene debajo.
};

uintptr_t g_base = 0;
bool g_tried = false;
bool g_restartWatched = false;
ChooseZonesFn g_chooseZones = nullptr;

// Lo que comparte OnFrame (hilo del juego) con el desvío, que podría correr en otro.
ZoneSet g_allyZones{};
std::atomic<int> g_extraForAllies{0};
std::atomic<int> g_extraForPlayers{0};
std::mutex g_playersMutex;
std::vector<guest_world::Position> g_players;

// Solo en el hilo del juego.
std::vector<Ally> g_allies;
std::pair<int, int> g_lastExtra{};
Clock::time_point g_nextFind{};

template <class T>
T Global(uintptr_t rva) {
  return *reinterpret_cast<const T*>(g_base + rva);
}

bool IsRoomForMoreZones() {
  return Global<uint32_t>(kObjectCountRva) * uint64_t{100} < Global<uint32_t>(kObjectLimitRva) * kMaxObjectPercent;
}

// Pide las zonas que el juego cargaría si el anfitrión estuviera donde está cada jugador.
// No caben todas: van primero las más cercanas a un jugador.
int AddZonesAroundPlayers(void* loader, uint32_t* wanted) {
  std::vector<guest_world::Position> players;
  {
    std::lock_guard lock(g_playersMutex);
    players = g_players;
  }
  const auto* loaded = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(loader) + kLoadedZonesOffset);
  const bool roomForMore = IsRoomForMoreZones();
  std::vector<std::pair<float, int>> missing;  // (distancia al jugador, zona)
  for (const auto& place : players) {
    std::array<uint32_t, kMaxZones / 32> around{};
    std::array<float, kMaxZones> distances{};
    if (!g_chooseZones(loader, around.data(), distances.data(), place.data())) {
      continue;
    }
    for (int zone = 0; zone < kMaxZones; ++zone) {
      const bool isLoaded = loaded[WordOf(zone)] & BitOf(zone);
      if ((around[WordOf(zone)] & ~wanted[WordOf(zone)] & BitOf(zone)) && (isLoaded || roomForMore)) {
        missing.emplace_back(distances[static_cast<size_t>(zone)] * (isLoaded ? kLoadedPreference : 1.0F), zone);
      }
    }
  }
  std::ranges::sort(missing);
  int total = 0;
  for (size_t i = 0; i < kMaxZones / 32; ++i) {
    total += std::popcount(wanted[i]);
  }
  const int limit = std::max(kMaxTotalZones - total, kMinGuestZones);
  int added = 0;
  for (const auto& [distance, zone] : missing) {
    if (added < limit && !(wanted[WordOf(zone)] & BitOf(zone))) {
      wanted[WordOf(zone)] |= BitOf(zone);
      ++added;
    }
  }
  return added;
}

int AddAllyZones(uint32_t* wanted) {
  int added = 0;
  for (size_t i = 0; i < g_allyZones.size(); ++i) {
    const uint32_t missing = g_allyZones[i].load(std::memory_order_relaxed) & ~wanted[i];
    wanted[i] |= missing;
    added += std::popcount(missing);
  }
  return added;
}

bool ChooseZonesDetour(void* loader, uint32_t* wanted, float* distances, const float* center) {
  const bool chosen = g_chooseZones(loader, wanted, distances, center);
  if (chosen && distances) {
    g_extraForAllies.store(AddAllyZones(wanted), std::memory_order_relaxed);
    g_extraForPlayers.store(AddZonesAroundPlayers(loader, wanted), std::memory_order_relaxed);
  }
  return chosen;
}

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_base + rva);
}

// Solo el anfitrión, y con la ciudad ya cargada.
bool IsHostInCity() {
  return Global<uint32_t>(kLoaderRva + kLoaderStepOffset) == kLoaderInWorld && game::session::InGame(g_base) &&
         game::session::IsHost(g_base);
}

bool IsChaosSquad() { return GameFunction<int (*)()>(kGetGameTypeRva)() == kGameTypeChaosSquad; }

// Dónde está cada jugador que ya tiene personaje. El de esta PC también sale, pero sus zonas ya están pedidas.
std::vector<guest_world::Position> FindPlayers() {
  std::vector<guest_world::Position> places;
  game::players::ForEach(g_base, [&](uint32_t, const float* place) {
    if (place) {
      places.push_back({place[0], place[1], place[2]});
    }
  });
  return places;
}

void SharePlayers(std::vector<guest_world::Position> players) {
  std::lock_guard lock(g_playersMutex);
  g_players = std::move(players);
}

std::string NameOf(const Actor* a) {
  char name[kActorNameSize]{};
  const auto text = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<const uint8_t*>(a) + kActorNameOffset);
  return text && memory::SafeCopy(text, name, sizeof(name) - 1) && name[0] ? name : "sin nombre";
}

CityZone* ZoneByIndex(int zone) {
  const auto map = Global<uintptr_t>(kLoaderRva + kZoneMapOffset);
  if (!map || zone < 0 || zone >= std::min(*reinterpret_cast<const int*>(map + kMapZoneCountOffset), kMaxZones)) {
    return nullptr;
  }
  auto* zones = *reinterpret_cast<CityZone**>(map + kMapZonesOffset);
  return zones ? zones + zone : nullptr;
}

int IndexOf(const CityZone* zone) {
  const CityZone* first = ZoneByIndex(0);
  const int index = zone && first ? static_cast<int>(zone - first) : -1;
  const CityZone* checked = ZoneByIndex(index);
  return checked && (checked->flags & kZoneUsable) == kZoneUsable ? index : -1;
}

int ZoneAt(const guest_world::Position& place) {
  const auto map = Global<uintptr_t>(kLoaderRva + kZoneMapOffset);
  return map ? IndexOf(reinterpret_cast<const CityZone* (*)(uintptr_t, const float*)>(g_base + kZoneAtRva)(map, place.data()))
             : -1;
}

void Update(Ally& ally, Actor* a) {
  const float* place = actors::PositionOf(a);
  ally.place = {place[0], place[1], place[2]};
  ally.zone = ZoneAt(ally.place);
  const auto* zoneSwitch = static_cast<const uint8_t*>(game::FindComponent(g_base, a, kZoneSwitchTypeRva));
  ally.ownerZone = zoneSwitch ? IndexOf(*reinterpret_cast<const CityZone* const*>(zoneSwitch + kSwitchZoneOffset)) : -1;
}

std::string Describe(const Ally& ally) {
  const auto me = guest_world::MyPosition();
  const auto state = [](int index) {
    const CityZone* zone = ZoneByIndex(index);
    return zone && zone->state == kZoneLoaded ? "cargada" : "sin cargar";
  };
  return std::format("{} en ({:.0f}, {:.0f}, {:.0f}), a {} de mí, su zona {} ({}), debajo {} ({})", ally.name, ally.place[0], ally.place[1],
                     ally.place[2],
                     me ? std::format("{:.0f} m", std::hypot(ally.place[0] - (*me)[0], ally.place[1] - (*me)[1],
                                                              ally.place[2] - (*me)[2]))
                        : "?",
                     ally.ownerZone, state(ally.ownerZone), ally.zone, state(ally.zone));
}

void FindNewAllies() {
  auto* slots = Global<Actor*>(actors::kSlotsRva);
  const auto* created = Global<const uint32_t*>(kCreatedListRva);
  const auto slotCount = Global<uint32_t>(actors::kSlotCountRva);
  const auto count = Global<uint32_t>(kCreatedCountRva);
  if (!slots || !created || count > slotCount) {
    return;
  }
  for (uint32_t i = 0; i < count; ++i) {
    if (created[i] >= slotCount) {
      continue;
    }
    Actor& a = slots[created[i]];
    if (!a.model || (a.flags & actors::kBusy) || !game::FindComponent(g_base, &a, kAllyBotTypeRva)) {
      continue;
    }
    const uint32_t ref = actors::RefOf(&a);
    if (std::ranges::none_of(g_allies, [ref](const Ally& ally) { return ally.ref == ref; })) {
      Ally& ally = g_allies.emplace_back(Ally{ref, NameOf(&a), {}, -1, -1});
      Update(ally, &a);
      log::Info("[Aliados] Cuido la zona de {}", Describe(ally));
    }
  }
}

void FollowAllies() {
  std::erase_if(g_allies, [](Ally& ally) {
    Actor* a = actors::FindByRef(g_base, ally.ref);
    if (a && a->model) {
      Update(ally, a);
      return false;
    }
    log::Info("[Aliados] Ya no está {}", Describe(ally));
    return true;
  });
}

// La zona donde reaparecería quien muera ahora, o -1.
int RespawnZone() {
  const auto* point = GameFunction<const RespawnPoint* (*)(void*, bool)>(kRespawnPointRva)(
      reinterpret_cast<void*>(g_base + kRespawnListRva), false);
  const float* place = point && point->checkpoint
                           ? GameFunction<const float* (*)(void*, uint32_t)>(kFindCheckpointRva)(
                                 reinterpret_cast<void*>(g_base + kLoaderRva + kCheckpointTableOffset), point->checkpoint)
                           : nullptr;
  return place ? ZoneAt({place[0], place[1], place[2]}) : -1;
}

bool RestartDetour(void* loader, uint32_t checkpoint, uint8_t flag) {
  log::Warn("[Zonas] El juego no encontró dónde reaparecer (punto 0x{:X}, zona {}) y reinicia el mundo", checkpoint, RespawnZone());
  return GameFunction<RestartFn>(kRestartRva)(loader, checkpoint, flag);
}

void ShareZones(int respawnZone) {
  std::array<uint32_t, kMaxZones / 32> zones{};
  int used = 0;
  const auto add = [&](int zone) {
    if (zone >= 0 && used < kMaxAllyZones && !(zones[WordOf(zone)] & BitOf(zone))) {
      zones[WordOf(zone)] |= BitOf(zone);
      ++used;
    }
  };
  // Por orden de importancia, por si no caben todas.
  add(respawnZone);
  for (const Ally& ally : g_allies) {
    add(ally.ownerZone);
  }
  for (const Ally& ally : g_allies) {
    add(ally.zone);
  }
  for (const Ally& ally : g_allies) {
    const auto [x, y, z] = ally.place;
    for (const auto& around : {guest_world::Position{x + kLookAhead, y, z}, {x - kLookAhead, y, z},
                               {x, y, z + kLookAhead}, {x, y, z - kLookAhead}}) {
      add(ZoneAt(around));
    }
  }
  for (size_t i = 0; i < zones.size(); ++i) {
    g_allyZones[i].store(zones[i], std::memory_order_relaxed);
  }
}

void ReportExtraZones() {
  const std::pair extra{g_extraForPlayers.load(std::memory_order_relaxed), g_extraForAllies.load(std::memory_order_relaxed)};
  if (extra != g_lastExtra) {
    g_lastExtra = extra;
    log::Info("[Zonas] Mantengo cargadas de más: {} por los invitados y {} por los aliados y el punto de reaparición | objetos: {} de {}",
              extra.first, extra.second, Global<uint32_t>(kObjectCountRva), Global<uint32_t>(kObjectLimitRva));
  }
}

void OnFrame() {
  const auto now = Clock::now();
  if (now < g_nextFind) {
    return;
  }
  g_nextFind = now + kFindInterval;
  const bool hosting = IsHostInCity();
  SharePlayers(hosting && !game::session::PlayingAlone(g_base) ? FindPlayers() : std::vector<guest_world::Position>{});
  int respawnZone = -1;
  if (hosting && IsChaosSquad()) {
    respawnZone = RespawnZone();
    FollowAllies();
    FindNewAllies();
  } else {
    g_allies.clear();
  }
  ShareZones(respawnZone);
  ReportExtraZones();
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  g_tried = g_tried || hook::Install("Zonas", "elegir zonas de la ciudad", g_base + kChooseZonesRva,
                                     kChooseZonesExpected, &ChooseZonesDetour, &g_chooseZones);
  if (!g_restartWatched) {
    const auto result = hook::RedirectCall(g_base + kRestartCallRva, g_base + kRestartRva,
                                           reinterpret_cast<const void*>(&RestartDetour));
    g_restartWatched = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Warn("[Zonas] No pude vigilar los reinicios del mundo al reaparecer");
    }
  }
}

}  // namespace so::zone_keeper
