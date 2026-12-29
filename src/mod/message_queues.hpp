#pragma once

// Da más espacio a las colas con las que el anfitrión cuenta a los demás qué hay
// en la ciudad (personas, su ropa, puertas...).
//
// El juego las vacía una vez por fotograma. Si en uno solo se junta más de lo
// que cabe (32 KB), tira el resto: en las otras PCs faltan personas, o aparecen
// sin cuerpo. Con colas de 8 MB ya no debería sobrar nada.
//
// Idea y direcciones: Sunset Overdrive Reborn (MIT), ver THIRD-PARTY-NOTICES.md.

#include <cstdint>

namespace so::message_queues {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::message_queues
