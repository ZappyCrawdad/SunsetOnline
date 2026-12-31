#include "mod/mode_switch.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/loading_screen.hpp"
#include "game/lobby.hpp"
#include "game/saves.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <cstddef>

namespace so::mode_switch {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using chaos_session::Mode;
using game::lobby::IsWaiting;
namespace loading_screen = game::loading_screen;

// ModeLobby::Update(sala, segundos): cada fotograma mientras estamos en el menú principal.
constexpr uintptr_t kLobbyUpdateRva = 0x2BAE30;
constexpr std::array<uint8_t, 13> kLobbyUpdateExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x40,  // sub rsp, 0x40
    0x83, 0x79, 0x08, 0x04,  // cmp dword ptr [rcx+8], 4
    0x48, 0x8B, 0xD9,        // mov rbx, rcx
};
using LobbyUpdateFn = void (*)(void* lobby, float seconds);
constexpr size_t kSaveLoadedOffset = 0x1C;  // byte: 1 = la partida guardada se leyó bien.

// ContinueLatest(sala): lo mismo que elegir "Continuar". Carga la partida más
// reciente y, cuando termina, la sala llama sola a StartGame. El desvío de
// chaos_squad.cpp lo convierte en Pelotón Caos si estaba pedido.
constexpr uintptr_t kContinueLatestRva = 0x2BA370;
using ContinueLatestFn = void (*)(void* lobby);

// ListSaves(sala): hace la lista de partidas guardadas y apunta cuál es la más
// reciente. La pantalla de título la llama al abrirse, pero nosotros llegamos
// antes. Cada guardado crea un archivo nuevo y borra el anterior, así que sin esto
// "Continuar" busca uno que ya no existe y el juego empieza una partida desde cero.
constexpr uintptr_t kListSavesRva = 0x2BA6F0;
struct SaveList {
  const void* first;
  const void* last;
};
using ListSavesFn = const SaveList* (*)(void* lobby);
constexpr uintptr_t kLatestSaveRva = 0x42ACB9C;  // uint32: el número de la más reciente.

constexpr auto kPatience = 20s;        // Si en este tiempo no empezó, que elija el jugador.
constexpr auto kLoadStarted = 8s;      // La carga del juego ya tuvo que pedir su propia pantalla.
constexpr int kMaxLoadingRequests = 3;
constexpr int kMaxReadRetries = 3;

enum class Step {
  Idle,
  Leaving,   // Saliendo al menú, o esperando a que se pueda empezar.
  Loading,   // Leyendo la partida guardada.
  Starting,  // El juego ya empieza; falta que ponga su pantalla de carga.
};

uintptr_t g_exeBase = 0;
bool g_hooked = false;
LobbyUpdateFn g_originalLobbyUpdate = nullptr;

// Todo esto se usa solo en el hilo del juego.
Step g_step = Step::Idle;
Clock::time_point g_stepSince{};
int g_loadingRequests = 0;  // Cuántas veces la pedimos en este cambio (el juego puede reiniciar la cuenta).
int32_t g_loggedLobbyState = -1;
int g_readRetries = 0;  // Cuántas veces más leer la partida del menú si falla.

void Enter(Step step) {
  g_step = step;
  g_stepSince = Clock::now();
}

void CoverScreen() {
  if (loading_screen::Requests(g_exeBase) <= 0 && g_loadingRequests < kMaxLoadingRequests) {
    ++g_loadingRequests;
    loading_screen::Request(g_exeBase);
  }
}

void Finish() {
  Enter(Step::Idle);
  loading_screen::Release(g_exeBase);
}

bool SavesBusy() {
  return game::saves::Busy(g_exeBase);
}

// Actualiza la lista de partidas y cuál es la más reciente. false si no hay ninguna.
bool RefreshSaves(void* lobby) {
  const SaveList* saves = reinterpret_cast<ListSavesFn>(g_exeBase + kListSavesRva)(lobby);
  return saves->first != saves->last;
}

void ContinueLatest(void* lobby) { reinterpret_cast<ContinueLatestFn>(g_exeBase + kContinueLatestRva)(lobby); }

void GiveUp() {
  log::Warn("[Cambio] No pude empezar solo (menú en estado {}); que elija el jugador", g_loggedLobbyState);
  chaos_session::TakeSwitch();
  chaos_session::CancelRequest();
  Finish();
}

void StartPending(void* lobby) {
  if (!chaos_session::SwitchPending()) {
    Finish();  // El jugador se adelantó y eligió él.
    return;
  }
  if (SavesBusy()) {
    return;  // Aún guarda la partida que acabamos de dejar.
  }
  if (!RefreshSaves(lobby)) {
    return;  // Sin partidas guardadas no hay nada que continuar.
  }
  ContinueLatest(lobby);
  if (IsWaiting(lobby)) {
    return;  // El juego aún no pudo; lo repetimos en el siguiente fotograma.
  }
  const Mode mode = chaos_session::TakeSwitch();
  if (mode == Mode::ChaosSquad) {
    chaos_session::Request();
  } else {
    chaos_session::CancelRequest();
  }
  log::Info("[Cambio] Menú listo; cargo la partida guardada {} y empiezo {}",
            *reinterpret_cast<const uint32_t*>(g_exeBase + kLatestSaveRva),
            mode == Mode::ChaosSquad ? "Pelotón Caos" : "la campaña");
  Enter(Step::Loading);
}

// Si la lectura falla, el juego empezaría una partida nueva desde cero. Antes de
// que lo haga, volvemos a dejar el menú esperando al jugador.
bool LoadFailed(void* lobby) {
  return game::lobby::State(lobby) == game::lobby::kLoadingSave && !SavesBusy() &&
         static_cast<const uint8_t*>(lobby)[kSaveLoadedOffset] == 0;
}

// Lo mismo cuando el jugador (o una invitación) eligió "Continuar" en el menú: volvemos a leerla.
void RetryRead(void* lobby) {
  if (g_step != Step::Idle || g_readRetries == 0) {
    return;
  }
  if (LoadFailed(lobby)) {
    --g_readRetries;
    game::lobby::State(lobby) = game::lobby::kWaiting;
    log::Warn("[Menú] La partida guardada no se pudo leer; lo intento otra vez (quedan {})", g_readRetries);
    if (RefreshSaves(lobby)) {
      ContinueLatest(lobby);
    }
  } else if (game::lobby::State(lobby) > game::lobby::kWaiting) {
    g_readRetries = 0;  // Ya empezó.
  }
}

// Con la carga del juego ya en pantalla, soltamos la nuestra.
void ReleaseWhenLoading() {
  if (g_step == Step::Starting &&
      (loading_screen::Requests(g_exeBase) >= 2 || Clock::now() - g_stepSince > kLoadStarted)) {
    log::Info("[Cambio] La carga del juego sigue por su cuenta (pantalla pedida {} veces)",
              loading_screen::Requests(g_exeBase));
    Finish();
  }
}

void LobbyUpdateDetour(void* lobby, float seconds) {
  const bool wasWaiting = IsWaiting(lobby);
  if (g_step == Step::Loading && LoadFailed(lobby)) {
    log::Warn("[Cambio] La partida guardada no se pudo leer; no empiezo para no crear una desde cero");
    game::lobby::State(lobby) = game::lobby::kWaiting;
    GiveUp();
  }
  RetryRead(lobby);
  g_originalLobbyUpdate(lobby, seconds);
  if (g_step == Step::Idle) {
    return;
  }
  const int32_t state = game::lobby::State(lobby);
  if (state != g_loggedLobbyState) {
    g_loggedLobbyState = state;
    log::Info("[Cambio] Menú principal en estado {}", state);
  }
  if (g_step == Step::Loading && state != game::lobby::kLoadingSave) {
    Enter(Step::Starting);
  } else if (g_step == Step::Leaving) {
    CoverScreen();
    // El juego termina de prepararse en el primer fotograma de la espera.
    if (wasWaiting && IsWaiting(lobby)) {
      StartPending(lobby);
    }
  }
}

// Corre siempre: en la partida, en las cargas y en el menú.
void OnFrame() {
  if ((g_step == Step::Leaving || g_step == Step::Loading) && Clock::now() - g_stepSince > kPatience) {
    GiveUp();
  } else {
    ReleaseWhenLoading();
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Cambio", "menú principal en cada fotograma", g_exeBase + kLobbyUpdateRva,
                             kLobbyUpdateExpected, &LobbyUpdateDetour, &g_originalLobbyUpdate);
  }
}

bool PrepareContinue() {
  if (SavesBusy()) {
    return false;
  }
  g_readRetries = RefreshSaves(reinterpret_cast<void*>(g_exeBase + game::lobby::kRva)) ? kMaxReadRetries : 0;
  return true;
}

void Begin(Mode mode, void (*exitToMenu)()) {
  if (g_step != Step::Idle) {
    return;
  }
  chaos_session::RequestSwitch(mode);
  g_loadingRequests = 0;
  g_loggedLobbyState = -1;
  Enter(Step::Leaving);
  exitToMenu();
  if (!g_originalLobbyUpdate) {
    // Sin ese aviso no podríamos quitar la pantalla de carga: que elija el jugador en el menú.
    log::Warn("[Cambio] No puedo empezar solo; el jugador tendrá que elegir en el menú");
    chaos_session::TakeSwitch();
    Enter(Step::Idle);
    return;
  }
  ++g_loadingRequests;
  loading_screen::Request(g_exeBase);
}

}  // namespace so::mode_switch
