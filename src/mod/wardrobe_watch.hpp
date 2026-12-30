#pragma once

// Diagnóstico: por qué algunos aliados se ven sin cuerpo (solo la cabeza y el arma).
//
// El cuerpo de un explorador son prendas sueltas: camisa, pantalón, zapatos... Cada una es
// un objeto aparte. Las elige el anfitrión al azar y el juego se las manda al invitado. Aquí
// se apunta qué prendas tiene cada aliado en ESTA PC y si tienen modelo. Comparando los
// registros de las dos PCs se ve si la prenda no llegó o si llegó y no se dibuja.
//
// Solo mira y escribe en el log; no cambia nada del juego.

#include <cstdint>

namespace so::wardrobe_watch {

void Init(uintptr_t exeBase);

}  // namespace so::wardrobe_watch
