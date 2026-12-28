#include "mod/mode_switch.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/loading_screen.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <cstddef>

namespace so::mode_switch {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using chaos_session::Mode;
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
constexpr size_t kLobbyRunningOffset = 0x08;
constexpr int32_t kLobbyRunning = 4;  // Si no, el estado puede ser el de la vez anterior.
constexpr size_t kLobbyStateOffset = 0x14;
constexpr int32_t kLobbyReady = 7;  // Ya leyó las partidas guardadas: se puede empezar.

// StartGame(sala, tipo, aviso): lo mismo que hace "Continuar". El desvío de
// chaos_squad.cpp lo convierte en Pelotón Caos si estaba pedido.
constexpr uintptr_t kStartGameRva = 0x2BB560;
using StartGameFn = void (*)(void* lobby, int32_t gameType, bool showPrompt);
constexpr int32_t kGameTypeCampaign = 0;

constexpr auto kPatience = 20s;        // Si en este tiempo no empezó, que elija el jugador.
constexpr auto kLoadStarted = 3s;      // La carga del juego ya tuvo que pedir su propia pantalla.
constexpr int kMaxLoadingRequests = 3;

enum class Step {
  Idle,
  Leaving,   // Saliendo al menú, o esperando a que se pueda empezar.
  Starting,  // Ya pedimos empezar; falta que el juego ponga su pantalla de carga.
};

uintptr_t g_exeBase = 0;
bool g_hooked = false;
LobbyUpdateFn g_originalLobbyUpdate = nullptr;

// Todo esto se usa solo en el hilo del juego.
Step g_step = Step::Idle;
Clock::time_point g_stepSince{};
int g_loadingRequests = 0;  // Cuántas veces la pedimos en este cambio (el juego puede reiniciar la cuenta).
int32_t g_loggedLobbyState = -1;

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

void GiveUp(const char* where, int32_t lobbyState) {
  log::Warn("[Cambio] No pude empezar solo ({}, menú en estado {}); que elija el jugador", where, lobbyState);
  chaos_session::TakeSwitch();
  chaos_session::CancelRequest();
  Finish();
}

bool Expired() { return Clock::now() - g_stepSince > kPatience; }

void StartPending(void* lobby) {
  const Mode mode = chaos_session::TakeSwitch();
  if (mode == Mode::None) {
    Finish();  // El jugador se adelantó y eligió él.
    return;
  }
  if (mode == Mode::ChaosSquad) {
    chaos_session::Request();
  } else {
    chaos_session::CancelRequest();
  }
  log::Info("[Cambio] Menú listo; empiezo {}", mode == Mode::ChaosSquad ? "Pelotón Caos" : "la campaña");
  Enter(Step::Starting);
  reinterpret_cast<StartGameFn>(g_exeBase + kStartGameRva)(lobby, kGameTypeCampaign, false);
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

int32_t LobbyField(void* lobby, size_t offset) {
  return *reinterpret_cast<const int32_t*>(static_cast<uint8_t*>(lobby) + offset);
}

void LobbyUpdateDetour(void* lobby, float seconds) {
  g_originalLobbyUpdate(lobby, seconds);
  if (g_step == Step::Idle) {
    return;
  }
  const int32_t state = LobbyField(lobby, kLobbyStateOffset);
  if (state != g_loggedLobbyState) {
    g_loggedLobbyState = state;
    log::Info("[Cambio] Menú principal en estado {}", state);
  }
  if (Expired()) {
    GiveUp(g_step == Step::Leaving ? "esperando al menú" : "esperando la carga", state);
  } else if (g_step == Step::Leaving) {
    CoverScreen();
    if (state == kLobbyReady && LobbyField(lobby, kLobbyRunningOffset) == kLobbyRunning) {
      StartPending(lobby);
    }
  }
}

// Solo corre dentro de una partida.
void OnFrame() {
  if (g_step == Step::Leaving && Expired()) {
    GiveUp("el juego no salió al menú", -1);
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
