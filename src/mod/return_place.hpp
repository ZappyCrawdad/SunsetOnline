#pragma once

// Volver a cargar la ciudad no mueve a quien andaba lejos.
//
// Al cancelar o repetir una misión, el juego recarga la ciudad de TODOS y los pone en el punto
// de control de la misión. Es lo correcto para quien la jugaba. Quien andaba en lo suyo, lejos,
// también ve la carga, pero al terminar vuelve a donde estaba.

#include <cstdint>

namespace so::return_place {

void Init(uintptr_t exeBase);

}  // namespace so::return_place
