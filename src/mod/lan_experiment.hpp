#pragma once

// Experimentos con el multijugador LAN. Cada "papel" (role):
//
//   Search: en el menú principal, buscar partidas en la red local.
//   Host:   LanHost hospeda en LAN cuando el juego arranca su partida. Ya en
//           el mundo, buscamos: el juego debería encontrarse a sí mismo.
//   Join:   buscar partidas en cuanto la red está lista (antes del menú), para
//           que LanHost se una a la primera en lugar de hospedar.
//
// Cada paso se hace una sola vez y se apunta en el log.

#include "core/memory.hpp"
#include "mod/lan_role.hpp"

#include <chrono>
#include <optional>

namespace so {

// Pide unirse a la partida encontrada (solo un invitado). Se hace en cuanto estemos dentro de la
// partida propia. CancelJoin lo olvida.
void RequestJoin();
void CancelJoin();
bool JoinRequested();

// Ctrl + F9 en una partida propia: el juego sale al menú principal y ahí title_menu entra otra
// vez como invitado. TakeLanJoin lo borra.
bool LanJoinWaiting();
bool TakeLanJoin();

class LanExperiment {
 public:
  explicit LanExperiment(const memory::Module& exe);
  void Tick();

 private:
  enum class Step { WaitForMoment, Searching, Done };

  bool IsRightMoment();
  bool JoinKeyPressed();
  bool IsHostingLan() const;
  void GoTo(Step step);
  bool TimeInStep(std::chrono::milliseconds delay) const;

  memory::Module exe_;
  LanRole role_;  // El de este momento: puede cambiar.
  bool keyWasDown_ = false;
  Step step_ = Step::WaitForMoment;
  std::chrono::steady_clock::time_point stepSince_{};
  std::optional<std::chrono::steady_clock::time_point> modeSince_;
};

}  // namespace so
