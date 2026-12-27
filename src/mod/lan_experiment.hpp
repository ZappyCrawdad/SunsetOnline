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

#include <chrono>
#include <optional>

namespace so {

// JoinLate: el invitado primero carga su propio mundo (como si jugara solo)
// y, ya dentro de la partida, busca la del anfitrión y se une a ella.
// JoinOnKey: igual que JoinLate, pero solo se une cuando el jugador pulsa
// Ctrl + F9 durante la partida (antes de eso juega solo, como siempre).
enum class LanRole { Off = 0, Search = 1, Host = 2, Join = 3, JoinLate = 4, JoinOnKey = 5 };

// Papeles que cargan su propio mundo primero y se unen después.
inline bool JoinsFromGameplay(LanRole role) { return role == LanRole::JoinLate || role == LanRole::JoinOnKey; }

const char* LanRoleName(LanRole role);

// Pide unirse a la partida encontrada, como si el jugador pulsara Ctrl + F9
// (solo con lan_role = 5). Se hace en cuanto estemos dentro de la partida.
void RequestJoin();

class LanExperiment {
 public:
  LanExperiment(const memory::Module& exe, LanRole role);
  void Tick();

 private:
  enum class Step { WaitForMoment, Searching, Done };

  bool IsRightMoment();
  bool IsHostingLan() const;
  void GoTo(Step step);
  bool TimeInStep(std::chrono::milliseconds delay) const;

  memory::Module exe_;
  LanRole role_;
  bool keyWasDown_ = false;
  Step step_ = Step::WaitForMoment;
  std::chrono::steady_clock::time_point stepSince_{};
  std::optional<std::chrono::steady_clock::time_point> modeSince_;
};

}  // namespace so
