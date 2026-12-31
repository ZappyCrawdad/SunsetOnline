#include "mod/player_map.hpp"

#include "core/byte_patch.hpp"
#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/player_icons_patch.hpp"
#include "game/players.hpp"
#include "game/scaleform.hpp"
#include "game/session.hpp"
#include "mod/menu_files.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace so::player_map {
namespace {

using Clock = std::chrono::steady_clock;
using game::scaleform::Value;

// --- Minimapa -----------------------------------------------------------------
// Cada cosa que sale en el minimapa tiene un MapElement; este es el tipo de los jugadores.
constexpr size_t kElementTypeOffset = 0x4C;
constexpr int kHeroType = 1;

// ¿Se esconde este tipo cuando está lejos? El juego lo pregunta por cada elemento.
constexpr uintptr_t kHidesFarCallRva = 0x53DA48;
constexpr uintptr_t kHidesFarRva = 0x53F0A0;
using HidesFarFn = bool (*)(int type);

// Lugar(ícono, salida, minimapa, elemento): la salida es {-x, altura, -y} en el minimapa.
constexpr uintptr_t kPlaceIconCallRva = 0x515293;
constexpr uintptr_t kPlaceIconRva = 0x5130F0;
constexpr size_t kRadarCenterOffset = 0xDFD0;  // float[2]
constexpr float kRadarEdge = 100.0F;           // El círculo que se ve mide 112.
using PlaceIconFn = float* (*)(void* icon, float* out, uint8_t* radar, const uint8_t* element);

// --- Mapa de la pausa (PauseMapUI) ----------------------------------------------
constexpr uintptr_t kMapUpdateRva = 0x4FCD40;
constexpr uintptr_t kMapUpdateSlotRva = 0x24B4620;
constexpr size_t kScreenStateOffset = 0x74;
constexpr int kScreenActive = 3;
constexpr size_t kMapStepOffset = 0xF8;  // Al abrirse manda sus datos por pasos...
constexpr int kMapReady = 8;             // ...y aquí ya terminó.
using MapUpdateFn = void (*)(void* screen, float seconds);

constexpr uintptr_t kCreateArrayRva = 0x1953C00;  // (pantalla, Value*)
constexpr size_t kReleaseSlot = 0x10 / 8;         // (dueño, Value*, datos)
constexpr size_t kPushBackSlot = 0x78 / 8;        // (dueño, datos, Value*)

constexpr auto kMapInterval = std::chrono::milliseconds(100);
constexpr double kOutOfSight = -20000;

uintptr_t g_exeBase = 0;
bool g_registered = false;
bool g_farReady = false;
bool g_placeReady = false;
bool g_mapReady = false;
bool g_arrowLogged = false;
Clock::time_point g_nextUpdate{};

struct Arrow {
  double x = kOutOfSight;
  double y = kOutOfSight;
  double heading = 0;
};

bool HidesFar(int type) {
  return type != kHeroType && reinterpret_cast<HidesFarFn>(g_exeBase + kHidesFarRva)(type);
}

float* PlaceIcon(void* icon, float* out, uint8_t* radar, const uint8_t* element) {
  float* result = reinterpret_cast<PlaceIconFn>(g_exeBase + kPlaceIconRva)(icon, out, radar, element);
  if (*reinterpret_cast<const int*>(element + kElementTypeOffset) != kHeroType) {
    return result;
  }
  const auto* center = reinterpret_cast<const float*>(radar + kRadarCenterOffset);
  const float x = -out[0] - center[0];
  const float y = -out[2] - center[1];
  if (const float distance = std::hypot(x, y); distance > kRadarEdge) {
    out[0] = -(center[0] + x * kRadarEdge / distance);
    out[2] = -(center[1] + y * kRadarEdge / distance);
  }
  return result;
}

// De metros a píxeles del mapa: los dos lugares de referencia que usa el propio mapa.
constexpr double ToMap(double world, double worldA, double worldB, double mapA, double mapB) {
  return mapA + (world - worldA) / (worldB - worldA) * (mapB - mapA);
}

Arrow ArrowFor(const float* position) {
  // Mientras carga la ciudad, el personaje espera en el centro exacto del mundo.
  constexpr float kWaitingRadius = 4.0F;
  if (!position || std::hypot(position[0], position[2]) < kWaitingRadius) {
    return {};
  }
  const float* forward = position - 4;  // La fila anterior de su matriz: hacia dónde mira.
  return {ToMap(position[0], -579.03, 877.83, 792, 3127), ToMap(position[2], 451.88, -458.38, 2417, 1035),
          -std::atan2(forward[0], forward[2]) * 180.0 / std::numbers::pi};
}

Value Number(double number) {
  Value value;
  value.type = Value::kNumber;
  value.number = number;
  return value;
}

// La función del menú que coloca "playerIcon<número>". De fábrica solo se usa con el 0.
void PlaceArrow(void* screen, int number, const Arrow& arrow) {
  Value place;
  reinterpret_cast<void (*)(void*, Value*)>(g_exeBase + kCreateArrayRva)(screen, &place);
  if ((place.type & Value::kManaged) == 0) {
    return;
  }
  void* data = const_cast<char*>(place.text);
  void** functions = *static_cast<void***>(place.owner);
  for (const double coordinate : {arrow.x, arrow.y}) {
    const Value value = Number(coordinate);
    reinterpret_cast<bool (*)(void*, void*, const Value*)>(functions[kPushBackSlot])(place.owner, data, &value);
  }
  const std::array args{Number(number), place, Number(arrow.heading)};
  reinterpret_cast<game::scaleform::CallScreenFn>(g_exeBase + game::scaleform::kCallScreenRva)(
      screen, "PlacePlayerIcon", args.data(), static_cast<uint32_t>(args.size()), nullptr, 0.0F, 0, nullptr);
  reinterpret_cast<void (*)(void*, Value*, void*)>(functions[kReleaseSlot])(place.owner, &place, data);
}

void UpdateArrows(void* screen) {
  std::array<Arrow, game::player_icons_patch::kMaxPlayers> others{};
  Arrow mine;
  size_t slot = 0;
  const uint32_t local = game::players::LocalHandle(g_exeBase);
  game::players::ForEach(g_exeBase, [&](uint32_t player, const float* position) {
    if (player == local) {
      mine = ArrowFor(position);
    } else if (slot < others.size()) {
      others[slot] = ArrowFor(position);
    }
    ++slot;  // También cuenta el de esta PC: así cada quien tiene el mismo color en todas.
  });
  for (size_t i = 0; i < others.size(); ++i) {
    PlaceArrow(screen, static_cast<int>(i) + 1, others[i]);
  }
  const auto placed = std::ranges::find_if(others, [](const Arrow& arrow) { return arrow.x != kOutOfSight; });
  if (!g_arrowLogged && placed != others.end()) {
    g_arrowLogged = true;
    log::Info("[Mapa] Primera flecha de otro jugador en el mapa de la pausa: {:.0f}, {:.0f}", placed->x, placed->y);
  }
  // La nuestra, al final: el menú recuerda la última como "la del jugador".
  if (mine.x != kOutOfSight) {
    PlaceArrow(screen, 0, mine);
  }
}

void MapUpdateDetour(void* screen, float seconds) {
  reinterpret_cast<MapUpdateFn>(g_exeBase + kMapUpdateRva)(screen, seconds);
  const auto* bytes = static_cast<const uint8_t*>(screen);
  const auto now = Clock::now();
  if (*reinterpret_cast<const int*>(bytes + kScreenStateOffset) != kScreenActive ||
      *reinterpret_cast<const int*>(bytes + kMapStepOffset) < kMapReady || now < g_nextUpdate ||
      !menu_files::Applied("map") || !game::session::InGame(g_exeBase)) {
    return;
  }
  g_nextUpdate = now + kMapInterval;
  UpdateArrows(screen);
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool Redirect(const char* what, uintptr_t callRva, uintptr_t targetRva, const void* replacement) {
  const auto result = hook::RedirectCall(g_exeBase + callRva, g_exeBase + targetRva, replacement);
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Mapa] No pude cambiar {}", what);
  }
  return result != hook::CallHookResult::NotReady;
}

bool HookMap() {
  const auto result = hook::ReplaceFunctionPointer(g_exeBase + kMapUpdateSlotRva, g_exeBase + kMapUpdateRva,
                                                   reinterpret_cast<uintptr_t>(&MapUpdateDetour));
  if (result == hook::PatchResult::Failed) {
    log::Error("[Mapa] No pude mostrar a los jugadores en el mapa de la pausa");
  }
  return result != hook::PatchResult::NotReady;
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_registered) {
    g_registered = true;
    menu_files::Register({"map", "flechas de los demás jugadores", &game::player_icons_patch::AddMapArrows});
    menu_files::Register({"radar", "punto de los demás jugadores más grande", &game::player_icons_patch::EnlargeRadarDots});
  }
  if (g_farReady && g_placeReady && g_mapReady) {
    return;
  }
  g_farReady = g_farReady || Redirect("la distancia del minimapa", kHidesFarCallRva, kHidesFarRva,
                                      reinterpret_cast<const void*>(&HidesFar));
  g_placeReady = g_placeReady || Redirect("el borde del minimapa", kPlaceIconCallRva, kPlaceIconRva,
                                          reinterpret_cast<const void*>(&PlaceIcon));
  g_mapReady = g_mapReady || HookMap();
  if (g_farReady && g_placeReady && g_mapReady) {
    log::Info("[Mapa] Los demás jugadores salen en el minimapa y en el mapa de la pausa");
  }
}

}  // namespace so::player_map
