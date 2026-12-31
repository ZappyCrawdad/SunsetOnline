#pragma once

// El papel de esta PC en el multijugador. Los demás módulos preguntan aquí.
//
// Nadie lo elige: todos son anfitriones de su propia partida, y se vuelven invitados
// mientras están en el grupo de otro (una invitación de Steam, o Ctrl + F9 en la red local).

namespace so {

// JoinLate: el invitado primero carga su propio mundo (como si jugara solo)
// y, ya dentro de la partida, busca la del anfitrión y se une a ella.
// JoinOnKey: igual que JoinLate, pero solo se une cuando el jugador lo pide.
enum class LanRole { Off = 0, Search = 1, Host = 2, Join = 3, JoinLate = 4, JoinOnKey = 5 };

// Papeles que cargan su propio mundo primero y se unen después.
inline bool JoinsFromGameplay(LanRole role) { return role == LanRole::JoinLate || role == LanRole::JoinOnKey; }

const char* LanRoleName(LanRole role);

namespace lan_role {

// Sin `autoJoin` (el ajuste de pruebas), todos los que juegan en red empiezan como anfitriones.
void Init(LanRole role, bool autoJoin);
LanRole Current();

// ¿Cambia solo? Únicamente entre anfitrión e invitado: los demás papeles son de pruebas.
bool CanSwitch();
// Pasa de anfitrión a invitado o al revés. Solo en el menú principal, seguido de RehostFromMenu.
void Switch();

}  // namespace lan_role
}  // namespace so
