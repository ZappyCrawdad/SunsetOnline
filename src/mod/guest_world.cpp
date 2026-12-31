#include "mod/guest_world.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/steam_tunnel.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

namespace so::guest_world {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// El cargador del mundo (GameLoadSystem), un objeto global.
constexpr uintptr_t kLoaderRva = 0x3ADEF80;
constexpr size_t kLoaderStepOffset = 0x1833C;
constexpr size_t kStartOverOffset = 0x18354;   // 1 = volver a elegir las partes y cargar otra vez.
constexpr size_t kLoaderCityOffset = 0x18088;  // City*
constexpr size_t kWantedPartsOffset = 0x18094;  // Un bit por parte de la ciudad que se pidió.
constexpr size_t kWantedZonesOffset = 0x218;    // Un bit por zona (archivo) que se pidió.
constexpr size_t kSkippedZonesOffset = 0xE18;   // Un bit por zona que no hay que esperar.
constexpr size_t kLevelOffset = 0x10;
constexpr size_t kLevelZoneCountOffset = 0x48;
constexpr int kStepAsking = 11;
constexpr int kStepWaiting = 12;
constexpr int kMaxZones = 0x1000;
constexpr int kMaxParts = 0x400;

struct City {
  uint8_t unknown[0x50];
  uint8_t* parts;
  int32_t count;
};
static_assert(offsetof(City, count) == 0x58);

// Una parte (hexágono) de la ciudad.
struct Part {
  uint8_t unknown0[0x38];
  const int16_t* zones[2];  // Los edificios y sus luces.
  uint8_t unknown1[0x5A - 0x48];
  int16_t zoneCount[2];
  uint8_t unknown2[0x66 - 0x5E];
  uint8_t flags;  // Bit 0: esta versión es la que toca.
  uint8_t state;
};
static_assert(sizeof(Part) == 0x68);
static_assert(offsetof(Part, zoneCount) == 0x5A && offsetof(Part, flags) == 0x66);

// GetNetGame(): lo que el anfitrión comparte con todos.
constexpr uintptr_t kGetNetGameRva = 0x12A3230;
constexpr size_t kPartSwitchesOffset = 0x578;  // Un bit por parte: ¿la usa el anfitrión?

// Dónde centra la ciudad el juego: en el personaje de esta PC. (netGame, float[3]) -> ¿hay?
constexpr uintptr_t kFocusRva = 0x1258230;
constexpr uintptr_t kZoneReadyRva = 0x1858490;  // (zona + 3) -> ¿ya está en memoria?
constexpr uintptr_t kDropZoneRva = 0x125D680;   // (cargador, zona) -> ¿la soltó?

// La llamada que busca el punto de inicio mientras el juego elige qué partes pedir.
constexpr uintptr_t kFindStartCallRva = 0x125DDCA;
constexpr uintptr_t kFindCheckpointRva = 0x287440;
using FindCheckpointFn = const float* (*)(void* table, uint32_t key);

constexpr uint8_t kPositionTopic = 7;  // Tema de los mensajes del mod (ver steam_tunnel).
constexpr auto kSendInterval = 500ms;
constexpr auto kPositionValidFor = 10s;
constexpr auto kCheckInterval = 1s;
constexpr auto kStuckAfter = 5s;
constexpr int kMaxRescues = 6;

std::optional<memory::Module> g_exe;
bool g_hooked = false;

std::mutex g_mutex;  // La posición llega desde el hilo del túnel.
Position g_hostPosition{};
Clock::time_point g_hostPositionAt{};

// Lo demás solo se usa en el hilo del juego.
Position g_start{};
bool g_startPending = false;
Clock::time_point g_nextSend{};
Clock::time_point g_nextCheck{};
Clock::time_point g_sameSince{};
int g_missing = -1;
int g_rescues = 0;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exe->base + rva);
}

uint8_t* Loader() { return reinterpret_cast<uint8_t*>(g_exe->base + kLoaderRva); }

// Las listas de bits del juego van de atrás hacia delante, en grupos de 32.
struct Bits {
  uint32_t* words;
  int size;
  uint32_t& Word(int i) const { return words[(size - 1 - i) >> 5]; }
  bool Has(int i) const { return (Word(i) >> (i & 31)) & 1; }
  void Clear(int i) const { Word(i) &= ~(1U << (i & 31)); }
};
Bits WantedZones() { return {&Field<uint32_t>(Loader(), kWantedZonesOffset), kMaxZones}; }
Bits SkippedZones() { return {&Field<uint32_t>(Loader(), kSkippedZonesOffset), kMaxZones}; }
Bits WantedParts() { return {&Field<uint32_t>(Loader(), kWantedPartsOffset), kMaxParts}; }

std::span<Part> CityParts() {
  const auto* city = Field<const City*>(Loader(), kLoaderCityOffset);
  if (!city || !city->parts || city->count <= 0 || city->count > kMaxParts) {
    return {};
  }
  return {reinterpret_cast<Part*>(city->parts), static_cast<size_t>(city->count)};
}

std::optional<Bits> HostParts() {
  auto* netGame = GameFunction<uint8_t* (*)()>(kGetNetGameRva)();
  if (!netGame) {
    return std::nullopt;
  }
  return Bits{&Field<uint32_t>(netGame, kPartSwitchesOffset), kMaxParts};
}

bool ZoneMissing(int zone) {
  return zone >= 0 && zone < kMaxZones && WantedZones().Has(zone) && !SkippedZones().Has(zone) &&
         !GameFunction<bool (*)(int)>(kZoneReadyRva)(zone + 3);
}

int CountMissingZones() {
  auto* level = Field<uint8_t*>(Loader(), kLevelOffset);
  if (!level) {
    return 0;
  }
  const int count = std::min(Field<int32_t>(level, kLevelZoneCountOffset), kMaxZones);
  int missing = 0;
  for (int zone = 0; zone < count; ++zone) {
    missing += ZoneMissing(zone) ? 1 : 0;
  }
  return missing;
}

// Mientras su mundo carga, el anfitrión está en el centro del mapa, debajo de la ciudad.
bool IsRealPlace(const Position& p) {
  return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]) &&
         !(std::abs(p[0]) < 4.0F && std::abs(p[2]) < 4.0F);
}

void OnPositionMessage(uint64_t, const uint8_t* data, size_t size) {
  Position place;
  if (size != sizeof(place)) {
    return;
  }
  std::memcpy(place.data(), data, sizeof(place));
  if (IsRealPlace(place)) {
    std::lock_guard lock(g_mutex);
    g_hostPosition = place;
    g_hostPositionAt = Clock::now();
  }
}

void SendMyPosition(Clock::time_point now) {
  if (now < g_nextSend) {
    return;
  }
  g_nextSend = now + kSendInterval;
  if (const auto place = MyPosition()) {
    steam_tunnel::SendToAll(kPositionTopic, place->data(), sizeof(*place));
  }
}

// Usa las mismas versiones de la ciudad que el anfitrión.
void CopyHostParts() {
  const auto host = HostParts();
  const auto parts = CityParts();
  if (!host || parts.empty()) {
    return;
  }
  bool anyOn = false;
  for (size_t i = 0; i < parts.size(); ++i) {
    anyOn = anyOn || host->Has(static_cast<int>(i));
  }
  if (!anyOn) {
    log::Warn("[Unirse] El anfitrión aún no me dijo qué partes de la ciudad usa; dejo las mías");
    return;
  }
  int off = 0;
  for (size_t i = 0; i < parts.size(); ++i) {
    const bool on = host->Has(static_cast<int>(i));
    parts[i].flags = static_cast<uint8_t>((parts[i].flags & ~1U) | (on ? 1U : 0U));
    off += on ? 0 : 1;
  }
  log::Info("[Unirse] La ciudad como la tiene el anfitrión: {} de {} partes apagadas", off, parts.size());
}

bool AskedForPartHostTurnedOff() {
  const auto host = HostParts();
  const int count = static_cast<int>(CityParts().size());
  const Bits wanted = WantedParts();
  for (int i = 0; host && i < count; ++i) {
    if (wanted.Has(i) && !host->Has(i)) {
      return true;
    }
  }
  return false;
}

const float* FindStartDetour(void* table, uint32_t key) {
  const float* original = GameFunction<FindCheckpointFn>(kFindCheckpointRva)(table, key);
  g_startPending = false;  // El de otra partida ya no vale, tampoco si ahora somos el anfitrión.
  if (!game::session::IsGuest(g_exe->base)) {
    return original;
  }
  CopyHostParts();
  const auto host = HostPosition();
  if (!host) {
    log::Warn("[Unirse] No sé dónde está el anfitrión; cargo la ciudad desde el punto de control");
    return original;
  }
  g_start = *host;
  g_startPending = true;
  log::Info("[Unirse] Cargo la ciudad alrededor del anfitrión: ({:.0f}, {:.0f}, {:.0f}); el juego iba a usar ({:.0f}, {:.0f}, {:.0f})",
            g_start[0], g_start[1], g_start[2], original ? original[0] : 0.0F, original ? original[1] : 0.0F,
            original ? original[2] : 0.0F);
  return g_start.data();
}

// Deja de esperar las partes de la ciudad que no llegan. Devuelve cuántas soltó.
int DropMissingParts() {
  const auto parts = CityParts();
  const Bits wanted = WantedParts();
  int dropped = 0;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (!wanted.Has(static_cast<int>(i))) {
      continue;
    }
    Part& part = parts[i];
    bool missing = false;
    for (int list = 0; list < 2; ++list) {
      for (int j = 0; part.zones[list] && j < part.zoneCount[list]; ++j) {
        missing = missing || ZoneMissing(part.zones[list][j]);
      }
    }
    if (!missing) {
      continue;
    }
    for (int list = 0; list < 2; ++list) {
      for (int j = 0; part.zones[list] && j < part.zoneCount[list]; ++j) {
        GameFunction<bool (*)(void*, int)>(kDropZoneRva)(Loader(), part.zones[list][j]);
      }
    }
    wanted.Clear(static_cast<int>(i));  // El juego la volverá a pedir cuando estemos cerca.
    part.state = 0;
    ++dropped;
  }
  return dropped;
}

void WatchLoad(Clock::time_point now) {
  const int step = Field<int32_t>(Loader(), kLoaderStepOffset);
  if (step != kStepAsking && step != kStepWaiting) {
    g_missing = -1;
    if (step > kStepWaiting) {
      g_rescues = 0;  // Esta carga ya pasó la espera.
    }
    return;
  }
  if (now < g_nextCheck) {
    return;
  }
  g_nextCheck = now + kCheckInterval;
  const int missing = CountMissingZones();
  if (missing != g_missing) {
    log::Info("[Unirse] Esperando la ciudad (paso {}): faltan {} zonas", step, missing);
    g_missing = missing;
    g_sameSince = now;
    return;
  }
  if (missing == 0 || now - g_sameSince < kStuckAfter || g_rescues >= kMaxRescues) {
    return;
  }
  g_sameSince = now;
  ++g_rescues;
  // Primero volvemos a pedir la ciudad; si tampoco llega, seguimos sin esas partes.
  if (g_rescues == 1 || AskedForPartHostTurnedOff()) {
    log::Warn("[Unirse] No llega nada nuevo (faltan {} zonas); pido la ciudad otra vez", missing);
    Field<uint8_t>(Loader(), kStartOverOffset) = 1;
  } else {
    log::Warn("[Unirse] Siguen faltando {} zonas; empiezo sin {} partes de la ciudad", missing, DropMissingParts());
  }
}

void OnFrame() {
  const uintptr_t base = g_exe->base;
  if (!game::session::InGame(base)) {
    return;
  }
  const auto now = Clock::now();
  if (!game::session::IsHost(base)) {
    WatchLoad(now);
  } else if (game::IsCurrentMode(*g_exe, game::GameMode::Gameplay)) {
    SendMyPosition(now);
  }
}

}  // namespace

std::optional<Position> MyPosition() {
  auto* netGame = GameFunction<void* (*)()>(kGetNetGameRva)();
  Position place{};
  if (netGame && GameFunction<bool (*)(void*, float*)>(kFocusRva)(netGame, place.data()) && IsRealPlace(place)) {
    return place;
  }
  return std::nullopt;
}

std::optional<Position> HostPosition() {
  std::lock_guard lock(g_mutex);
  if (g_hostPositionAt == Clock::time_point{} || Clock::now() - g_hostPositionAt > kPositionValidFor) {
    return std::nullopt;
  }
  return g_hostPosition;
}

std::optional<Position> TakeStart() {
  return std::exchange(g_startPending, false) ? std::optional(g_start) : std::nullopt;
}

void Init(const memory::Module& exe) {
  g_exe = exe;
  steam_tunnel::OnMessage(kPositionTopic, &OnPositionMessage);
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (g_hooked) {
    return;
  }
  switch (hook::RedirectCall(g_exe->base + kFindStartCallRva, g_exe->base + kFindCheckpointRva,
                             reinterpret_cast<const void*>(&FindStartDetour))) {
    case hook::CallHookResult::NotReady:
      return;
    case hook::CallHookResult::Installed:
      log::Info("[Unirse] Desvío de \"dónde empieza a cargar la ciudad\" instalado");
      break;
    case hook::CallHookResult::Failed:
      log::Error("[Unirse] No se pudo instalar el desvío de \"dónde empieza a cargar la ciudad\"");
      break;
  }
  g_hooked = true;
}

}  // namespace so::guest_world
