#include "mod/challenge_players.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/players.hpp"
#include "game/scaleform.hpp"
#include "game/session.hpp"
#include "mod/own_pace.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace so::challenge_players {
namespace {

namespace players = game::players;

constexpr int32_t kMaxPlayers = 8;  // Tamaño de la tabla del juego.

// --- El desafío ------------------------------------------------------------------
constexpr size_t kPlayersOffset = 0x58;  // La máscara de participantes.
constexpr size_t kPhaseOffset = 0x70;
constexpr size_t kFadedOffset = 0x111;     // byte: ya fundió a negro esta pantalla.
constexpr size_t kLoadHoldsOffset = 0x118;  // > 0: tiene puesta la pantalla de carga.
constexpr size_t kCurtainOffset = 0x51;     // byte: al aceptar los resultados puso el telón negro.
constexpr int32_t kPhaseNone = 0;
constexpr int32_t kPhaseLastLoading = 3;  // De la 1 a la 3 está cargando.
constexpr int32_t kPhaseRunning = 7;
constexpr int32_t kPhaseReloading = 10;

// PhaseChanged(desafío, cambios): lo que hace cada PC cuando el desafío cambia de fase.
constexpr uintptr_t kPhaseChangedRva = 0x637A90;
constexpr std::array<uint8_t, 15> kPhaseChangedExpected{
    0x48, 0x89, 0x5C, 0x24, 0x10,  // mov [rsp+0x10], rbx
    0x48, 0x89, 0x6C, 0x24, 0x18,  // mov [rsp+0x18], rbp
    0x48, 0x89, 0x74, 0x24, 0x20,  // mov [rsp+0x20], rsi
};
using PhaseChangedFn = void (*)(void* tracker, void* changes);

// --- El marcador del desafío -------------------------------------------------------
constexpr uintptr_t kHudRva = 0x52B7D0;  // (0) -> la interfaz de esta PC.
constexpr size_t kTimerOffset = 0x15E8;
constexpr size_t kScoreOffset = 0xFF90;
constexpr uintptr_t kStopTimerRva = 0x541B50;  // (reloj)
constexpr uintptr_t kShowTimerRva = 0x541870;  // (reloj, visible)
constexpr uintptr_t kHideScoreRva = 0x532800;  // (puntos)
constexpr const char* kHideScoreCounter = "HidePersistentScoreCounter";

// --- El telón de los resultados ------------------------------------------------------
// Lo quita la función que termina el desafío, pero esa solo trabaja en el anfitrión.
constexpr uintptr_t kHideCurtainRva = 0x52F940;  // (interfaz, segundos, retraso)
constexpr float kCurtainSeconds = 0.5F;          // Los mismos tiempos que usa el juego.

// --- Los aros de las carreras ----------------------------------------------------------
// RingChanged(aro, cambios): lo que hace cada PC cuando le toca a otro aro. El marcador solo sale a
// los participantes, pero el aro se dibuja en todas las PCs.
constexpr uintptr_t kRingChangedRva = 0x629A30;
constexpr std::array<uint8_t, 10> kRingChangedExpected{
    0x48, 0x89, 0x5C, 0x24, 0x10,  // mov [rsp+0x10], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x60,        // sub rsp, 0x60
};
constexpr size_t kRingActorOffset = 0x08;
constexpr size_t kRingCurrentOffset = 0x48;  // La máscara de quienes tienen que pasar por él.
constexpr size_t kRingNextOffset = 0x50;     // La de quienes lo tienen después.
constexpr uintptr_t kHideModelRva = 0x1815C50;  // (modelo). Solo deja de dibujarse: el aro sigue funcionando.
using RingChangedFn = void (*)(void* ring, void* changes);

// --- Alejarse ------------------------------------------------------------------------
// IsOutside(desafío, personaje). El juego pregunta por cada participante, y con uno solo que
// lleve unos segundos fuera del área todos pierden.
constexpr uintptr_t kIsOutsideRva = 0x6389A0;
constexpr uintptr_t kIsOutsideCallRva = 0x63AA1F;
using IsOutsideFn = bool (*)(void* tracker, void* actor);

// --- Volver a la ciudad ----------------------------------------------------------------
// Al salir de un desafío el juego reinicia el mundo, y eso vuelve a colocar a TODOS los jugadores.
constexpr uintptr_t kRestartRva = 0x1260AA0;  // (mundo, punto, bandera)
constexpr uintptr_t kRestartCallRva = 0x63CFDD;
using RestartFn = bool (*)(void* world, uint32_t checkpoint, uint8_t flag);

// --- Los guiones -------------------------------------------------------------------------
// Corren en el anfitrión y buscan el desafío del jugador de esa PC. Si es de un invitado que anda
// lejos, el anfitrión no participa y el guion no encontraría ninguno.
constexpr uintptr_t kLocalChallengeRva = 0x63C390;   // (gestor) -> desafío del jugador de esta PC
constexpr uintptr_t kPlayerChallengeRva = 0x63DDF0;  // (tabla, jugador) -> su desafío
constexpr size_t kTableOffset = 0x10;                // La tabla, dentro del gestor.
constexpr std::array<uintptr_t, 10> kScriptCallRvas{0x26B1C5, 0x26CF62, 0x62E1B8, 0x62E7C8, 0x62EBC8,
                                                    0x62F798, 0x62FD98, 0x6303E8, 0x63361A, 0x634179};
using LocalChallengeFn = void* (*)(void* manager);

uintptr_t g_base = 0;
bool g_phaseHooked = false;
bool g_ringHooked = false;
bool g_callsRedirected = false;
PhaseChangedFn g_phaseChanged = nullptr;
RingChangedFn g_ringChanged = nullptr;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_base + rva);
}

uint64_t BitOf(uint32_t player) {
  const int32_t index = players::IndexOf(g_base, player);
  return index >= 0 && index < kMaxPlayers ? 1ull << index : 0;
}

// Pelotón Caos es una partida en equipo: ahí participan todos, estén donde estén.
bool InSharedStory() { return !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base); }

uint64_t Everyone() {
  const uint32_t count = std::min<uint32_t>(game::session::PlayerCount(g_base), kMaxPlayers);
  return (1ull << count) - 1;
}

// ¿Hay algún jugador lejos del de esta PC? (Quien está cargando cuenta como lejos.)
bool SomeoneIsFar() {
  const uint64_t me = BitOf(players::LocalHandle(g_base));
  return me != 0 && WithNearby(me) != Everyone();
}

void HideScoreboard() {
  auto* hud = GameFunction<uint8_t* (*)(int)>(kHudRva)(0);
  if (!hud) {
    return;
  }
  GameFunction<void (*)(void*)>(kStopTimerRva)(hud + kTimerOffset);
  GameFunction<void (*)(void*, bool)>(kShowTimerRva)(hud + kTimerOffset, false);
  GameFunction<void (*)(void*)>(kHideScoreRva)(hud + kScoreOffset);
  GameFunction<game::scaleform::CallScreenFn>(game::scaleform::kCallScreenRva)(hud, kHideScoreCounter, nullptr, 0,
                                                                             nullptr, 0.0F, 0, nullptr);
}

void PhaseChangedDetour(void* tracker, void* changes) {
  g_phaseChanged(tracker, changes);
  if (Field<int32_t>(tracker, kPhaseOffset) == kPhaseRunning && LeftOut(tracker)) {
    log::Info("[Desafío] Empezó un desafío de otro jugador que está lejos; quito su marcador de esta pantalla");
    HideScoreboard();
  }
}

void RingChangedDetour(void* ring, void* changes) {
  g_ringChanged(ring, changes);
  const uint64_t racers = Field<uint64_t>(ring, kRingCurrentOffset) | Field<uint64_t>(ring, kRingNextOffset);
  const uint64_t me = BitOf(players::LocalHandle(g_base));
  if (racers == 0 || me == 0 || (racers & me) != 0 || game::session::PlayingAlone(g_base)) {
    return;
  }
  void* model = Field<void*>(Field<void*>(ring, kRingActorOffset), 0);
  if (model) {
    log::Info("[Desafío] Oculto un aro de la carrera de otro jugador");
    GameFunction<void (*)(void*)>(kHideModelRva)(model);
  }
}

// Solo se pierde por alejarse cuando ya no queda ningún participante en el área.
bool IsOutsideDetour(void* tracker, void* actor) {
  const auto isOutside = GameFunction<IsOutsideFn>(kIsOutsideRva);
  if (!isOutside(tracker, actor)) {
    return false;
  }
  const uint64_t participants = Field<uint64_t>(tracker, kPlayersOffset);
  bool someoneInside = false;
  players::ForEach(g_base, [&](uint32_t player, const float*) {
    void* other = (participants & BitOf(player)) != 0 ? players::ActorOf(g_base, player) : nullptr;
    someoneInside = someoneInside || (other && other != actor && !isOutside(tracker, other));
  });
  return !someoneInside;
}

bool RestartDetour(void* world, uint32_t checkpoint, uint8_t flag) {
  if (game::session::IsHost(g_base) && InSharedStory() && SomeoneIsFar()) {
    log::Info("[Desafío] Terminó el desafío y hay jugadores lejos: no reinicio la ciudad, para no mover a nadie");
    return false;
  }
  return GameFunction<RestartFn>(kRestartRva)(world, checkpoint, flag);
}

void* ScriptChallenge(void* manager) {
  void* mine = GameFunction<LocalChallengeFn>(kLocalChallengeRva)(manager);
  if (mine || !game::session::IsHost(g_base) || game::session::PlayingAlone(g_base)) {
    return mine;
  }
  const auto ofPlayer = GameFunction<void* (*)(void*, int32_t)>(kPlayerChallengeRva);
  for (int32_t player = 0; player < kMaxPlayers; ++player) {
    void* tracker = ofPlayer(static_cast<uint8_t*>(manager) + kTableOffset, player);
    if (tracker && Field<int32_t>(tracker, kPhaseOffset) == kPhaseRunning) {
      return tracker;
    }
  }
  return nullptr;
}

// Devuelve false si el juego todavía no está listo y hay que volver a intentarlo.
bool Redirect(uintptr_t call, uintptr_t target, const void* replacement, const char* what) {
  const auto result = hook::RedirectCall(g_base + call, g_base + target, replacement);
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Desafío] No pude vigilar {} (+0x{:X})", what, call);
  }
  return result != hook::CallHookResult::NotReady;
}

bool RedirectCalls() {
  if (!Redirect(kIsOutsideCallRva, kIsOutsideRva, reinterpret_cast<const void*>(&IsOutsideDetour),
                "quién se sale del área")) {
    return false;
  }
  Redirect(kRestartCallRva, kRestartRva, reinterpret_cast<const void*>(&RestartDetour), "el regreso a la ciudad");
  for (const uintptr_t call : kScriptCallRvas) {
    Redirect(call, kLocalChallengeRva, reinterpret_cast<const void*>(&ScriptChallenge), "los guiones del desafío");
  }
  return true;
}

}  // namespace

uint64_t WithNearby(uint64_t chosenBy) {
  if (!game::session::IsHost(g_base) || game::session::PlayingAlone(g_base)) {
    return chosenBy;
  }
  if (!InSharedStory()) {
    return chosenBy | Everyone();
  }
  std::array<const float*, kMaxPlayers> places{};
  players::ForEach(g_base, [&](uint32_t player, const float* place) {
    const int32_t index = players::IndexOf(g_base, player);
    if (index >= 0 && index < kMaxPlayers) {
      places[index] = place;
    }
  });
  uint64_t result = chosenBy;
  for (int32_t chooser = 0; chooser < kMaxPlayers; ++chooser) {
    const float* from = (chosenBy >> chooser & 1) != 0 ? places[chooser] : nullptr;
    for (int32_t other = 0; from && other < kMaxPlayers; ++other) {
      const float* to = places[other];
      if (to && std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]) <= own_pace::kTogetherDistance) {
        result |= 1ull << other;
      }
    }
  }
  return result;
}

bool LeftOut(void* tracker) {
  if (Field<int32_t>(tracker, kPhaseOffset) == kPhaseNone || game::session::PlayingAlone(g_base)) {
    return false;
  }
  const uint64_t me = BitOf(players::LocalHandle(g_base));
  return me != 0 && (Field<uint64_t>(tracker, kPlayersOffset) & me) == 0;
}

void UpdateLeftOut(void* tracker, void (*update)(void* tracker, float seconds), float seconds) {
  const int32_t phase = Field<int32_t>(tracker, kPhaseOffset);
  const bool loading = phase <= kPhaseLastLoading || phase == kPhaseReloading;
  auto& holds = Field<int32_t>(tracker, kLoadHoldsOffset);
  auto& faded = Field<uint8_t>(tracker, kFadedOffset);
  // El juego tapa la pantalla una sola vez por desafío: le decimos que ya lo hizo.
  faded = loading ? 1 : 0;
  holds = loading ? 1000 : 0;
  update(tracker, seconds);
  faded = 0;
  holds = 0;
}

void ReleaseCurtain(void* tracker) {
  auto& curtain = Field<uint8_t>(tracker, kCurtainOffset);
  void* hud = curtain != 0 ? GameFunction<void* (*)(int)>(kHudRva)(0) : nullptr;
  if (!hud) {
    return;
  }
  log::Info("[Desafío] El desafío terminó con el telón negro puesto; lo quito");
  GameFunction<void (*)(void*, float, float)>(kHideCurtainRva)(hud, kCurtainSeconds, kCurtainSeconds);
  curtain = 0;
}

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  g_phaseHooked = g_phaseHooked || hook::Install("Desafío", "cambiar de fase", g_base + kPhaseChangedRva,
                                                 kPhaseChangedExpected, &PhaseChangedDetour, &g_phaseChanged);
  g_ringHooked = g_ringHooked || hook::Install("Desafío", "aros de las carreras", g_base + kRingChangedRva,
                                               kRingChangedExpected, &RingChangedDetour, &g_ringChanged);
  g_callsRedirected = g_callsRedirected || RedirectCalls();
}

}  // namespace so::challenge_players
