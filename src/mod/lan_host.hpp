#pragma once

// Convierte el "hospedar" automático del juego en una partida LAN de verdad.
//
// De fábrica, GameNet_HostGame solo prepara una partida local. Desviamos su
// llamada a GameNetManager_Host y, según el papel:
//   Host: creamos la sesión de red y le pedimos que hospede.
//   Join: si la búsqueda encontró una partida, nos unimos a ella
//         (GameNetManager_Join, lo mismo que haría el menú de partidas).
// En ambos casos el juego termina el arranque por su cuenta.
//
// El juego hace esa llamada él solo al llegar al menú principal, así que todo
// ocurre en su propio hilo y antes de cargar el mundo.

#include "core/memory.hpp"
#include "mod/lan_role.hpp"

namespace so {

// Para el papel JoinLate: se une a la primera partida encontrada usando el
// gestor de red y el aviso (callback) que el juego usó al arrancar. Devuelve
// false si aún no los conocemos o si el juego rechaza la unión.
bool JoinFoundRoomFromGameplay();

// El jugador cambió de papel en el menú principal: vuelve a crear la partida del
// menú (de red o local) con el papel nuevo. Desde cualquier hilo.
void RehostFromMenu();
bool RehostPending();

// Desde el menú principal: se une a la partida encontrada en vez de crear la del menú. Solo si
// el personaje ya está leído (ver direct_join.hpp).
void JoinFoundRoomFromMenu();

class LanHost {
 public:
  explicit LanHost(const memory::Module& exe);

  // Instala el desvío en cuanto el código del juego esté listo en memoria.
  void Tick();

 private:
  memory::Module exe_;
  bool finished_ = false;
};

}  // namespace so
