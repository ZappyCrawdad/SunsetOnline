#include "mod/lan_experiment.hpp"

#include "core/log.hpp"

#include <windows.h>

#include <atomic>

#include "game/game_info.hpp"
#include "game/net_info.hpp"
#include "game/session.hpp"
#include "mod/guest_exit.hpp"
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
std::atomic<bool> g_lanJoin{false};

}  // namespace

void RequestJoin() { g_joinRequested = true; }
void CancelJoin() { g_joinRequested = false; }
bool JoinRequested() { return g_joinRequested; }
bool LanJoinWaiting() { return g_lanJoin; }
bool TakeLanJoin() { return g_lanJoin.exchange(false); }

LanExperiment::LanExperiment(const memory::Module& exe) : exe_(exe), role_(lan_role::Current()) {}

// Ctrl + F9, en una partida en la que jugamos solos.
bool LanExperiment::JoinKeyPressed() {
  const bool keyDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F9) & 0x8000);
  const bool pressed = keyDown && !keyWasDown_;
  keyWasDown_ = keyDown;
  if (!pressed) {
    return false;
  }
  if (!game::IsCurrentMode(exe_, game::GameMode::Gameplay)) {
    log::Info("[LAN] Ctrl + F9: entra primero a la partida y vuelve a pulsarlo");
    return false;
  }
  if (!game::session::PlayingAlone(exe_.base)) {
    log::Info("[LAN] Ctrl + F9: ya hay más jugadores en esta partida");
    return false;
  }
  return true;
}

// Cuándo empezar a buscar, según el papel.
bool LanExperiment::IsRightMoment() {
  if (role_ == LanRole::JoinOnKey) {
    const bool pressed = JoinKeyPressed();
    if (g_joinRequested && game::IsCurrentMode(exe_, game::GameMode::Gameplay)) {
      g_joinRequested = false;
      if (!game::session::PlayingAlone(exe_.base)) {
        return false;  // Ya estamos con alguien: no hay a quién unirse.
      }
      log::Info("[LAN] Me uno a la partida del anfitrión...");
      return true;
    }
    if (pressed) {
      log::Info("[LAN] Ctrl + F9: buscando partidas para unirme...");
    }
    return pressed;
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
  if (const LanRole role = lan_role::Current(); role != role_) {
    role_ = role;
    modeSince_.reset();
    GoTo(Step::WaitForMoment);
  }
  if (role_ == LanRole::Host && JoinKeyPressed()) {
    log::Info("[LAN] Ctrl + F9: salgo al menú principal para volver a entrar como invitado");
    g_lanJoin = true;
    guest_exit::RequestMainMenu();
  }
  if (g_lanJoin && game::IsCurrentMode(exe_, game::GameMode::Gameplay) && !game::session::PlayingAlone(exe_.base)) {
    g_lanJoin = false;  // Alguien entró antes de que saliéramos: ya no salimos.
  }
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
        // Si sale de esa partida, puede volver a unirse más tarde.
        GoTo(role_ == LanRole::JoinOnKey ? Step::WaitForMoment : Step::Done);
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
