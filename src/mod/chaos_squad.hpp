#pragma once

// Chaos Squad (en el código del juego se llama "Riot Squad").
//
// Lo que encontramos en Sunset.exe:
//   - El juego tiene un "tipo de partida": 0 = campaña, 1 = Chaos Squad.
//     Según ese número elige su "GameManager" (GameManagerCampaign o
//     GameManagerRiotSquad) y qué lista de mundos usar.
//   - Todo se decide en ModeLobby_StartGame(lobby, tipo, ...). Esa función
//     todavía sabe arrancar el tipo 1, pero en PC nadie la llama con un 1: el
//     menú y las cabinas que lo hacían en Xbox se quitaron.
//
// Este módulo desvía ModeLobby_StartGame y, si el jugador eligió Chaos Squad en
// el menú principal (ver title_menu.hpp), cambia el 0 por un 1. Antes comprueba que el juego tenga algún mundo de
// Chaos Squad; si no lo tiene, deja la campaña normal y lo apunta en el log.
//
// También observa al "director" de Chaos Squad (GameManagerRiotSquad) y
// apunta en el log en qué estado está, para saber dónde se queda esperando.

#include "core/memory.hpp"

namespace so {

// El distrito de la próxima partida (1 = Area1...). Se elige en el menú principal.
int District();
inline constexpr int kDistricts = 4;  // Area5 y Area6 (los DLC) no traen misiones de Chaos Squad.
void SetDistrict(int district);      // Lo guarda en el .ini.

class ChaosSquad {
 public:
  // areaIndex: qué zona de la ciudad usar si nadie la elige (0 = la primera).
  ChaosSquad(const memory::Module& exe, bool enabled, int areaIndex);

  // Instala el desvío en cuanto el código del juego esté listo en memoria.
  void Tick();

 private:
  memory::Module exe_;
  bool startHooked_ = false;
  bool updateHooked_ = false;
  bool spawnHooked_ = false;
  bool warpHooked_ = false;
  bool checkpointHooked_ = false;
  bool missionsHooked_ = false;
  bool playerWarpHooked_ = false;
  bool saveHooked_ = false;
};

}  // namespace so
