#pragma once

// Salida de emergencia para una misión de Chaos Squad que se atoró.
//
// Las misiones no tienen un límite de tiempo: si algo sale mal (por ejemplo, desaparecen
// los personajes que hay que escoltar), la ronda se queda ahí para siempre. Con
// Ctrl + F8 durante 2 segundos, el anfitrión da la misión por fallida y la ronda sigue.
// Es la misma llamada que hace el juego cuando el equipo falla.

#include <cstdint>

namespace so::mission_rescue {

void Init(uintptr_t exeBase);

// Una vez por fotograma, en el hilo del juego. `script`: el guion de la misión en curso (nullptr = ninguna).
void Update(const char* script);

}  // namespace so::mission_rescue
