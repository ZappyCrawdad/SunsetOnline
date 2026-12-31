#include "mod/player_guard.hpp"
#include "game/component.hpp"
#include "game/game_info.hpp"
#include "game/loading_screen.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/spawn_settle.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"

#include <chrono>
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
void (*g_originalWarp)(void*, const Matrix*, uint8_t, void*, uint32_t) = nullptr;

namespace {

// GetPosition(actor) -> float[3].
constexpr uintptr_t kActorPositionRva = 0x1CE1C0;
constexpr uintptr_t kWarpProcessorTypeRva = 0x3B40A30;

constexpr float kCenterRadius = 0.5F;      // Más cerca que esto de (0,0,0) es "el centro exacto".
constexpr float kCreatedAtCenterRadius = 5.0F;    // En horizontal: el jugador recién creado está aquí.
constexpr float kSecondsBetweenPlacements = 0.5F;  // Damos tiempo a que haga efecto antes de repetir.
constexpr int kMaxPlacements = 10;
constexpr float kSecondsJustSpawned = 12.0F;       // Después, quien esté en el centro llegó caminando.
constexpr float kJumpDistance = 25.0F;     // Metros en una sola vuelta para contarlo como salto.
constexpr float kFellBelow = -40.0F;       // La ciudad está entre 10 y 90 m de altura: esto ya es debajo del mapa.
constexpr float kRescueHeight = 1.0F;      // Lo devolvemos un poco por encima del suelo.
constexpr float kSecondsBetweenRescues = 3.0F;
constexpr int kMaxRescues = 5;
constexpr auto kCoverPatience = std::chrono::seconds(20);  // La carga y la espera del suelo juntas duran mucho menos.
constexpr float kReportSeconds = 1.0F;     // Cada cuánto apuntamos la posición...
constexpr int kReportsPerSpawn = 10;       // ...y cuántas veces tras aparecer.

using Vec3 = std::array<float, 3>;

uintptr_t g_exeBase = 0;
Matrix g_spawn{};
bool g_hasSpawn = false;
Vec3 g_last{};
bool g_hasLast = false;
int g_placements = 0;
float g_sinceSpawn = 0;
float g_sincePlacement = 0;
int g_rescues = 0;
float g_sinceRescue = 0;
float g_sinceReport = 0;
int g_reports = 0;
SpawnSettle g_settle;     // Solo al empezar la partida, no al reaparecer.
std::chrono::steady_clock::time_point g_coveredSince{};
bool g_covered = false;   // Tenemos puesta la pantalla de carga.
int g_putBacks = 0;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

Vec3 PositionOf(const Matrix& matrix) { return {matrix[12], matrix[13], matrix[14]}; }

float Distance(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// Lleva al jugador a su punto de aparición. false si aún no se puede.
bool WarpToSpawn(void* actor) {
  void* processor = game::FindComponent(g_exeBase, actor, kWarpProcessorTypeRva);
  if (!processor || !g_originalWarp) {
    return false;
  }
  Matrix where = g_spawn;
  where[13] += kRescueHeight;
  g_originalWarp(processor, &where, 0, nullptr, 0);
  g_hasLast = false;
  return true;
}

bool IsAtCenter(const Vec3& position) { return std::hypot(position[0], position[2]) < kCreatedAtCenterRadius; }

// El juego crea al jugador en el centro del mapa. true si lo estamos moviendo.
bool PlaceIfAtCenter(void* actor, const Vec3& now, float dt) {
  g_sincePlacement += dt;
  g_sinceSpawn += dt;
  if (g_sinceSpawn > kSecondsJustSpawned || !IsAtCenter(now) || IsAtCenter(PositionOf(g_spawn)) || g_placements >= kMaxPlacements) {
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

// Los invitados no tienen activa la sesión de Pelotón Caos: solo están en la partida de otro.
bool InChaos() { return chaos_session::Active() || game::session::IsChaosSquad(g_exeBase); }

void Uncover() {
  g_settle.Stop();
  if (g_covered) {
    g_covered = false;
    game::loading_screen::Release(g_exeBase);
  }
}

// La partida empieza, pero quizá el suelo aún no existe. Con la pantalla de carga puesta,
// lo devolvemos a su sitio hasta que se quede de pie.
void Settle(void* actor, const Vec3& now, float dt) {
  switch (g_settle.Sample(now, dt, game::IsCurrentMode({g_exeBase}, game::GameMode::Gameplay))) {
    case SpawnSettle::Result::Waiting:
      return;
    case SpawnSettle::Result::PutBack:
      if (WarpToSpawn(actor)) {
        ++g_putBacks;
      }
      return;
    case SpawnSettle::Result::Standing:
      log::Info("[Jugador] De pie en ({:.1f}, {:.1f}, {:.1f}); quito la pantalla de carga. Sin suelo: {} veces", now[0], now[1],
                now[2], g_putBacks);
      break;
    case SpawnSettle::Result::GaveUp:
      log::Warn("[Jugador] El suelo no llega en ({:.1f}, {:.1f}, {:.1f}); quito la pantalla de carga", now[0], now[1], now[2]);
      break;
  }
  Uncover();
}

// Si la partida se corta mientras esperamos el suelo, nadie más quitaría la pantalla de carga.
void OnFrame() {
  if (g_covered && (!game::session::InGame(g_exeBase) || std::chrono::steady_clock::now() - g_coveredSince > kCoverPatience)) {
    Uncover();
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void OnSpawn(const Matrix& where) {
  g_spawn = where;
  g_hasSpawn = true;
  g_hasLast = false;
  g_placements = 0;
  g_sinceSpawn = 0;
  g_sincePlacement = kSecondsBetweenPlacements;  // El primer intento, sin esperar.
  g_rescues = 0;
  g_sinceRescue = 0;
  g_sinceReport = 0;
  g_reports = 0;
  if (!InChaos() || !game::IsCurrentMode({g_exeBase}, game::GameMode::Loading)) {
    return;
  }
  g_putBacks = 0;
  g_settle.Begin(PositionOf(where));
  if (!g_covered) {
    g_covered = true;
    g_coveredSince = std::chrono::steady_clock::now();
    game::loading_screen::Request(g_exeBase);
  }
}

void WarpDetour(void* processor, const Matrix* where, uint8_t flags, void* attachedTo, uint32_t extra) {
  void* callers[4] = {};
  RtlCaptureStackBackTrace(1, 4, callers, nullptr);
  auto rva = [&](int i) { return callers[i] ? reinterpret_cast<uintptr_t>(callers[i]) - g_exeBase : 0; };
  const Vec3 target = PositionOf(*where);
  const bool blocked = InChaos() && g_hasSpawn && Distance(target, Vec3{}) < kCenterRadius;
  log::Info("[Jugador] Teletransporte a ({:.1f}, {:.1f}, {:.1f}){} | pedido desde +0x{:X}, +0x{:X}, +0x{:X}, +0x{:X}", target[0],
            target[1], target[2], blocked ? " IGNORADO: es el centro del mapa" : "", rva(0), rva(1), rva(2), rva(3));
  if (!blocked) {
    g_originalWarp(processor, where, flags, attachedTo, extra);
  }
}

void Update(float dt) {
  if (!g_hasSpawn || !InChaos()) {
    return;
  }
  void* actor = game::players::ActorOf(g_exeBase, game::players::LocalHandle(g_exeBase));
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

  if (g_settle.Active()) {
    Settle(actor, now, dt);
    return;
  }
  const bool fell = now[1] < kFellBelow;
  if (fell && g_rescues < kMaxRescues && g_sinceRescue >= kSecondsBetweenRescues) {
    Rescue(actor, now);
  }
}

}  // namespace so::player_guard
