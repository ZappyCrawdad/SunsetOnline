#pragma once

// La sala original de Pelotón Caos ("Chaos Squad Lobby"): elegir distrito, ver a los
// jugadores e invitar.
//
// La pantalla sigue completa en el juego (PopupRiotSquadMenuUI), pero en PC nadie la abre y
// su botón "Buscar" pregunta a un servicio de Xbox que ya no existe. Aquí la abrimos desde la
// pestaña "Pelotón Caos" de la pausa (chaos_tab.hpp) y le damos lo que le falta:
//   * Los jugadores: los de la sala de Steam, en lugar de los del grupo de Xbox.
//   * "Buscar": empieza la partida en el distrito marcado, con esta PC como dice su papel.
//   * "Invitar": abre la ventana de invitar amigos de Steam.
//
// El líder (la estrella) es el dueño de la sala de Steam. Un invitado no puede buscar mientras
// el anfitrión está en su sala; la partida empieza sola cuando él ya está jugando.
//
// También se abre sola en el menú principal, al aceptar la invitación de un amigo (title_menu.hpp).

#include <cstdint>

namespace so::chaos_lobby {

void Init(uintptr_t exeBase);
void Tick();

bool Ready();   // ¿Está preparada para abrirse?
// En el hilo del juego. start: empieza la partida; se llama con la sala ya cerrada.
// followHost: entrar con el anfitrión, aunque ya esté jugando.
void Open(void (*start)(), bool followHost = false);
void Close();
bool IsOpen();  // También mientras se abre o se cierra.
bool ClosedToPlay();  // ¿La última vez se cerró para empezar la partida? (si no, el jugador solo la cerró)

}  // namespace so::chaos_lobby
