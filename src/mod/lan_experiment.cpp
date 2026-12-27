#include "mod/lan_experiment.hpp"

#include "core/log.hpp"

#include <windows.h>

#include <atomic>

#include "game/game_info.hpp"
#include "game/net_info.hpp"
#include "mod/lan_host.hpp"
#include "mod/room_finder.hpp"

namespace so {
namespace {

using namespace std::chrono_literals;

constexpr auto kWaitInMenu = 5s;       // Para que el menú termine de cargar.
constexpr auto kWaitInGameplay = 10s;  // Para que el mundo termine de cargar.
// JoinLate solo necesita que el mundo se haya preparado una vez: en cuanto
// estamos en la partida ya está, así que esperamos poco.
constexpr auto kWaitBeforeLateJoin = 2s;
constexpr auto kSearchGiveUp = 10s;    // La búsqueda del juego dura unos 2,5 s.

std::atomic<bool> g_joinRequested{false};

}  // namespace

void RequestJoin() { g_joinRequested = true; }

const char* LanRoleName(LanRole role) {
  switch (role) {
    case LanRole::Off:    return "apagado";
    case LanRole::Search: return "buscar (menú principal)";
    case LanRole::Host:   return "hospedar en LAN y buscarse a sí mismo";
    case LanRole::Join:   return "buscar al arrancar y unirse a la primera partida";
    case LanRole::JoinLate: return "cargar el mundo solo y, ya en la partida, unirse a la primera encontrada";
    case LanRole::JoinOnKey: return "jugar solo y unirse a la primera partida encontrada al pulsar Ctrl + F9";
  }
  return "?";
}

LanExperiment::LanExperiment(const memory::Module& exe, LanRole role) : exe_(exe), role_(role) {}

// Cuándo empezar a buscar, según el papel.
bool LanExperiment::IsRightMoment() {
  if (role_ == LanRole::JoinOnKey) {
    // Solo dentro de la partida y cuando el jugador pulsa Ctrl + F9.
    const bool keyDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F9) & 0x8000);
    const bool pressed = keyDown && !keyWasDown_;
    keyWasDown_ = keyDown;
    if (g_joinRequested && game::IsCurrentMode(exe_, game::GameMode::Gameplay)) {
      g_joinRequested = false;
      log::Info("[LAN] Me uno a la partida de la sala de Steam...");
      return true;
    }
    if (!pressed) {
      return false;
    }
    if (!game::IsCurrentMode(exe_, game::GameMode::Gameplay)) {
      log::Info("[LAN] Ctrl + F9: entra primero a la partida y vuelve a pulsarlo");
      return false;
    }
    log::Info("[LAN] Ctrl + F9: buscando partidas para unirme...");
    return true;
  }
  if (role_ == LanRole::Join) {
    // Lo antes posible: en cuanto exista el buscador LAN.
    return memory::SafeRead<uintptr_t>(exe_.base + game::net::kRoomListLanRva).value_or(0) != 0;
  }
  const auto mode = role_ == LanRole::Search ? game::GameMode::Lobby : game::GameMode::Gameplay;
  if (!game::IsCurrentMode(exe_, mode)) {
    modeSince_.reset();
    return false;
  }
  const auto now = std::chrono::steady_clock::now();
  if (!modeSince_) {
    modeSince_ = now;
  }
  const auto wait = role_ == LanRole::Search     ? kWaitInMenu
                    : role_ == LanRole::JoinLate ? kWaitBeforeLateJoin
                                                 : kWaitInGameplay;
  return now - *modeSince_ >= wait;
}

bool LanExperiment::IsHostingLan() const {
  using namespace game::net;
  const auto gameNet = memory::SafeRead<uintptr_t>(exe_.base + kGameNetRva).value_or(0);
  const auto session = gameNet ? memory::SafeRead<uintptr_t>(gameNet + kGameNetSessionOffset).value_or(0) : 0;
  return session != 0;
}

void LanExperiment::GoTo(Step step) {
  step_ = step;
  stepSince_ = std::chrono::steady_clock::now();
}

bool LanExperiment::TimeInStep(std::chrono::milliseconds delay) const {
  return std::chrono::steady_clock::now() - stepSince_ >= delay;
}

void LanExperiment::Tick() {
  switch (step_) {
    case Step::WaitForMoment:
      if (!IsRightMoment()) {
        return;
      }
      if (role_ == LanRole::Host && !IsHostingLan()) {
        log::Warn("[LAN] No hay sesión de red; no tiene sentido buscarse a sí mismo");
        GoTo(Step::Done);
        return;
      }
      GoTo(room_finder::Start(exe_) ? Step::Searching : Step::Done);
      return;

    case Step::Searching:
      if (JoinsFromGameplay(role_) && room_finder::FirstRoom()) {
        log::Info("[LAN] Ya estoy en mi propio mundo; ahora me uno a la partida encontrada...");
        JoinFoundRoomFromGameplay();
        GoTo(Step::Done);
        return;
      }
      if (room_finder::Finished() || TimeInStep(kSearchGiveUp)) {
        if (!room_finder::Finished()) {
          log::Warn("[LAN] La búsqueda no avisó que terminara");
        } else if (JoinsFromGameplay(role_)) {
          log::Warn("[LAN] No encontré ninguna partida; me quedo jugando solo");
        }
        // Con Ctrl + F9 se puede volver a intentar cuando se quiera.
        GoTo(role_ == LanRole::JoinOnKey ? Step::WaitForMoment : Step::Done);
      }
      return;

    case Step::Done:
      return;
  }
}

}  // namespace so
