#include "mod/player_guard.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"

#include <cmath>

#include <windows.h>

namespace so::player_guard {

const uintptr_t kWarpRva = 0x4AFB30;
const std::array<uint8_t, 10> kWarpExpected{
    0x48, 0x8B, 0xC4,  // mov rax, rsp
    0x55,              // push rbp
    0x56,              // push rsi
    0x57,              // push rdi
    0x41, 0x56,        // push r14
    0x41, 0x57,        // push r15
};
void (*g_originalWarp)(void*, const Matrix*, bool, void*, uint32_t) = nullptr;

namespace {

// Recorrer los jugadores de la partida, igual que lo hace el juego:
//   Begin(lista, &it); IsValid(&it); Resolve(&it.handle) -> jugador
//   GetActorId(jugador, &id); FindActor(tabla, id) -> actor
constexpr uintptr_t kPlayerListRva = 0x3539700;
constexpr uintptr_t kPlayersBeginRva = 0x12A9030;
constexpr uintptr_t kPlayersIsValidRva = 0x12A91B0;
constexpr uintptr_t kResolveHandleRva = 0x198BF80;
constexpr uintptr_t kPlayerActorIdRva = 0x12A9D10;
constexpr uintptr_t kActorTableRva = 0x316BD50;
constexpr uintptr_t kFindActorRva = 0x1290530;
struct PlayerIterator {
  void* list;
  uint32_t handle;
  int32_t index;
};

// GetPosition(actor) -> float[3].
constexpr uintptr_t kActorPositionRva = 0x1CE1C0;
// Buscar un componente del actor por su tipo. Hay dos listas, según el actor.
constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;
constexpr size_t kIndexedComponentsOffset = 0x80;
constexpr size_t kIndexedComponentCountOffset = 0x88;
constexpr size_t kPlainComponentsOffset = 0x58;
constexpr uintptr_t kFindIndexedComponentRva = 0x198B8C0;
constexpr uintptr_t kFindPlainComponentRva = 0x17EBE20;

constexpr float kCenterRadius = 0.5F;      // Más cerca que esto de (0,0,0) es "el centro exacto".
constexpr float kCreatedAtCenterRadius = 5.0F;    // En horizontal: el jugador recién creado está aquí.
constexpr float kSecondsBetweenPlacements = 0.5F;  // Damos tiempo a que haga efecto antes de repetir.
constexpr int kMaxPlacements = 10;
constexpr float kJumpDistance = 25.0F;     // Metros en una sola vuelta para contarlo como salto.
constexpr float kFallDepth = 40.0F;        // Metros por debajo de la aparición para contarlo como caída.
constexpr float kRescueHeight = 1.0F;      // Lo devolvemos un poco por encima del suelo.
constexpr float kSecondsBetweenRescues = 3.0F;
constexpr int kMaxRescues = 5;
constexpr float kReportSeconds = 1.0F;     // Cada cuánto apuntamos la posición...
constexpr int kReportsPerSpawn = 10;       // ...y cuántas veces tras aparecer.

using Vec3 = std::array<float, 3>;

uintptr_t g_exeBase = 0;
bool g_enabled = false;
Matrix g_spawn{};
bool g_hasSpawn = false;
Vec3 g_last{};
bool g_hasLast = false;
int g_placements = 0;
float g_sincePlacement = 0;
int g_rescues = 0;
float g_sinceRescue = 0;
float g_sinceReport = 0;
int g_reports = 0;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

Vec3 PositionOf(const Matrix& matrix) { return {matrix[12], matrix[13], matrix[14]}; }

float Distance(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// El personaje del primer jugador (el de esta PC), o nullptr si aún no existe.
void* FindLocalActor() {
  PlayerIterator it{};
  GameFunction<void* (*)(void*, PlayerIterator*)>(kPlayersBeginRva)(reinterpret_cast<void*>(g_exeBase + kPlayerListRva), &it);
  if (!GameFunction<bool (*)(PlayerIterator*)>(kPlayersIsValidRva)(&it)) {
    return nullptr;
  }
  void* player = GameFunction<void* (*)(uint32_t*)>(kResolveHandleRva)(&it.handle);
  if (!player) {
    return nullptr;
  }
  uint32_t id = 0;
  GameFunction<uint32_t* (*)(void*, uint32_t*)>(kPlayerActorIdRva)(player, &id);
  return id != 0 ? GameFunction<void* (*)(void*, uint32_t)>(kFindActorRva)(reinterpret_cast<void*>(g_exeBase + kActorTableRva), id)
                 : nullptr;
}

void* FindWarpProcessor(void* actor) {
  auto* bytes = static_cast<uint8_t*>(actor);
  void* type = reinterpret_cast<void*>(g_exeBase + kWarpProcessorTypeRva);
  const bool indexed = *reinterpret_cast<uint16_t*>(bytes + kIndexedComponentCountOffset) != 0;
  using FindFn = void* (*)(void*, void*);
  return indexed ? GameFunction<FindFn>(kFindIndexedComponentRva)(bytes + kIndexedComponentsOffset, type)
                 : GameFunction<FindFn>(kFindPlainComponentRva)(bytes + kPlainComponentsOffset, type);
}

// Lleva al jugador a su punto de aparición. false si aún no se puede.
bool WarpToSpawn(void* actor) {
  void* processor = FindWarpProcessor(actor);
  if (!processor || !g_originalWarp) {
    return false;
  }
  Matrix where = g_spawn;
  where[13] += kRescueHeight;
  g_originalWarp(processor, &where, false, nullptr, 0);
  g_hasLast = false;
  return true;
}

bool IsAtCenter(const Vec3& position) { return std::hypot(position[0], position[2]) < kCreatedAtCenterRadius; }

// El juego crea al jugador en el centro del mapa. true si lo estamos moviendo.
bool PlaceIfAtCenter(void* actor, const Vec3& now, float dt) {
  g_sincePlacement += dt;
  if (!IsAtCenter(now) || IsAtCenter(PositionOf(g_spawn)) || g_placements >= kMaxPlacements) {
    return false;
  }
  if (g_sincePlacement >= kSecondsBetweenPlacements && WarpToSpawn(actor)) {
    ++g_placements;
    g_sincePlacement = 0;
    log::Info("[Jugador] Creado en el centro del mapa ({:.1f}, {:.1f}, {:.1f}); lo llevo a su punto de aparición (intento {})",
              now[0], now[1], now[2], g_placements);
  }
  return true;
}

void Rescue(void* actor, const Vec3& from) {
  if (!WarpToSpawn(actor)) {
    log::Warn("[Jugador] Cayó del mapa, pero no encontré cómo devolverlo");
    g_rescues = kMaxRescues;  // No insistimos.
    return;
  }
  ++g_rescues;
  g_sinceRescue = 0;
  log::Info("[Jugador] Cayó del mapa en ({:.1f}, {:.1f}, {:.1f}); lo devuelvo a su punto de aparición, intento {} de {}", from[0],
            from[1], from[2], g_rescues, kMaxRescues);
}

}  // namespace

void Init(uintptr_t exeBase, bool enabled) {
  g_exeBase = exeBase;
  g_enabled = enabled;
}

void OnSpawn(const Matrix& where) {
  g_spawn = where;
  g_hasSpawn = true;
  g_hasLast = false;
  g_placements = 0;
  g_sincePlacement = kSecondsBetweenPlacements;  // El primer intento, sin esperar.
  g_rescues = 0;
  g_sinceRescue = 0;
  g_sinceReport = 0;
  g_reports = 0;
}

void WarpDetour(void* processor, const Matrix* where, bool flag, void* attachedTo, uint32_t extra) {
  void* callers[4] = {};
  RtlCaptureStackBackTrace(1, 4, callers, nullptr);
  auto rva = [&](int i) { return callers[i] ? reinterpret_cast<uintptr_t>(callers[i]) - g_exeBase : 0; };
  const Vec3 target = PositionOf(*where);
  const bool blocked = g_enabled && g_hasSpawn && Distance(target, Vec3{}) < kCenterRadius;
  log::Info("[Jugador] Teletransporte a ({:.1f}, {:.1f}, {:.1f}){} | pedido desde +0x{:X}, +0x{:X}, +0x{:X}, +0x{:X}", target[0],
            target[1], target[2], blocked ? " IGNORADO: es el centro del mapa" : "", rva(0), rva(1), rva(2), rva(3));
  if (!blocked) {
    g_originalWarp(processor, where, flag, attachedTo, extra);
  }
}

void Update(float dt) {
  if (!g_enabled || !g_hasSpawn) {
    return;
  }
  void* actor = FindLocalActor();
  if (!actor) {
    return;
  }
  Vec3 now{};
  const auto* position = GameFunction<const float* (*)(void*)>(kActorPositionRva)(actor);
  if (!position || !memory::SafeCopy(reinterpret_cast<uintptr_t>(position), now.data(), sizeof(now))) {
    return;
  }
  g_sinceRescue += dt;
  g_sinceReport += dt;
  if (PlaceIfAtCenter(actor, now, dt)) {
    return;
  }
  if (g_hasLast && Distance(now, g_last) > kJumpDistance) {
    log::Info("[Jugador] Salto de ({:.1f}, {:.1f}, {:.1f}) a ({:.1f}, {:.1f}, {:.1f})", g_last[0], g_last[1], g_last[2], now[0],
              now[1], now[2]);
  } else if (g_reports == 0 || (g_reports < kReportsPerSpawn && g_sinceReport >= kReportSeconds)) {
    log::Info("[Jugador] Está en ({:.1f}, {:.1f}, {:.1f})", now[0], now[1], now[2]);
    ++g_reports;
    g_sinceReport = 0;
  }
  g_last = now;
  g_hasLast = true;

  const bool fell = now[1] < g_spawn[13] - kFallDepth;
  if (fell && g_rescues < kMaxRescues && g_sinceRescue >= kSecondsBetweenRescues) {
    Rescue(actor, now);
  }
}

}  // namespace so::player_guard
