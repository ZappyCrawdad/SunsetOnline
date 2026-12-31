#pragma once

// Sala de Steam para jugar por internet.
//
// El papel sale de mod/lan_role y cambia solo, en el menú principal: quien invita es el
// anfitrión y quien acepta una invitación es el invitado, mientras siga en esa sala.
//
//   Anfitrión: al abrir su partida crea una sala de Steam solo
//   para amigos. Invita con Ctrl + F10, o desde la lista de amigos de Steam
//   (Shift + Tab).
//   Invitado: al aceptar la invitación (o "Unirse a la partida"
//   en Steam) entra a la sala y, ya dentro de su mundo, se une al anfitrión. Si estaba
//   jugando solo, se queda en su partida mientras el anfitrión no empiece (group_wait.hpp).
//
// Todo el tráfico del juego entre los de la sala pasa por mod/steam_tunnel.

#include "core/memory.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace so::steam_lobby {

void Init(const memory::Module& exe);
void Tick();  // En el bucle del mod (cada medio segundo).

struct Member {
  uint64_t id;
  std::string name;
  bool owner;  // El anfitrión, que es quien creó la sala.
};
// Los demás jugadores de la sala. Vacío si no hay sala.
std::vector<Member> OtherMembers();

// Por dónde va el anfitrión. Lo comparte con los de la sala, para que los invitados lo esperen
// en la sala de Pelotón Caos (Lobby) y empiecen cuando él ya está dentro (Playing). Campaign:
// ya juega la campaña. None: está en el menú principal.
enum class HostStage { None, Lobby, Playing, Campaign };
HostStage HostChaosStage();  // En un invitado. None si no hay sala.

// ¿Esta PC es invitada en la sala de otro? Entonces el anfitrión manda.
bool InHostsLobby();

// ¿Está en la sala de otro, pero sigue en su propia partida hasta que él empiece?
bool WaitingInOwnGame();

// ¿La última invitación de esta PC salió de la sala de Pelotón Caos, y aún no empieza?
bool InvitedToChaos();

// ¿Se aceptó una invitación y falta que el menú principal la atienda? TakeInvite lo borra.
bool InviteWaiting();
bool TakeInvite();

// Abre la ventana de invitar amigos. Si no hay sala, esta PC pasa a ser anfitriona y la crea
// (solo en el menú principal: en una partida ya empezada solo avisa al jugador).
void OpenInvite();

// Deja la sala. El anfitrión empieza otra vacía; el invitado, en el menú, pasa a ser anfitrión.
void LeaveGroup();

}  // namespace so::steam_lobby
