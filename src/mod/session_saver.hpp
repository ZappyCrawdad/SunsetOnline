#pragma once

// Guarda tu personaje cada pocos minutos mientras juegas con otros, y si se corta la conexión.
//
// Lo que ganas o gastas (dinero, munición, ropa, armas, mapas) vive en tu PC,
// también cuando eres invitado. El juego lo guarda al terminar misiones y al
// salir de la partida; entre medias, un cierre haría perder las compras.
// Aquí pedimos un guardado normal del juego cada cierto tiempo, igual que
// Sunset Overdrive Reborn (MIT): github.com/KowabungaOfficial.

#include "core/memory.hpp"

namespace so::session_saver {

void Init(const memory::Module& exe);

}  // namespace so::session_saver
