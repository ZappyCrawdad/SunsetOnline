#pragma once

// El papel de esta PC en el multijugador. Se lee del .ini al arrancar y el
// jugador lo puede cambiar en el menú principal. Los demás módulos preguntan aquí.

namespace so {

// JoinLate: el invitado primero carga su propio mundo (como si jugara solo)
// y, ya dentro de la partida, busca la del anfitrión y se une a ella.
// JoinOnKey: igual que JoinLate, pero solo se une cuando el jugador pulsa
// Ctrl + F9 durante la partida (antes de eso juega solo, como siempre).
enum class LanRole { Off = 0, Search = 1, Host = 2, Join = 3, JoinLate = 4, JoinOnKey = 5 };

// Papeles que cargan su propio mundo primero y se unen después.
inline bool JoinsFromGameplay(LanRole role) { return role == LanRole::JoinLate || role == LanRole::JoinOnKey; }

const char* LanRoleName(LanRole role);

namespace lan_role {

// Sin `autoJoin` (el ajuste de pruebas), los papeles que se unen solos pasan a JoinOnKey.
void Init(LanRole role, bool autoJoin);
LanRole Current();

// ¿Se puede cambiar en el menú? Solo entre anfitrión e invitado: los demás papeles son de pruebas.
bool CanSwitch();
// Pasa de anfitrión a invitado o al revés, y lo guarda en el .ini.
void Switch();

}  // namespace lan_role
}  // namespace so
