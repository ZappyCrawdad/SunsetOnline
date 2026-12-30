#pragma once

// La sala original de Pelotón Caos ("Chaos Squad Lobby"): elegir distrito, ver a los
// jugadores e invitar.
//
// La pantalla sigue completa en el juego (PopupRiotSquadMenuUI), pero en PC nadie la abre y
// su botón "Buscar" pregunta a un servicio de Xbox que ya no existe. Aquí la abrimos desde el
// menú principal y le damos lo que le falta:
//   * Los jugadores: los de la sala de Steam, en lugar de los del grupo de Xbox.
//   * "Buscar": empieza la partida en el distrito marcado, con esta PC como dice su papel.
//   * "Invitar": abre la ventana de invitar amigos de Steam.
//
// En un invitado, mientras el anfitrión está en su sala, el líder es el anfitrión: la pantalla
// no deja buscar y la partida empieza sola cuando él ya está jugando.

#include <cstdint>

namespace so::chaos_lobby {

// start: empieza la partida. Se llama en el hilo del juego, con la sala ya cerrada.
void Init(uintptr_t exeBase, void (*start)());
void Tick();

bool Ready();   // ¿Está preparada para abrirse?
// En el hilo del juego. followHost: entrar con el anfitrión, aunque ya esté jugando.
void Open(bool followHost);
bool IsOpen();  // También mientras se abre o se cierra.

}  // namespace so::chaos_lobby
