#pragma once

// Cambia algunos textos de los menús mientras se juega Chaos Squad.
//
// El menú de pausa ya tiene una opción que vuelve al menú principal (en
// Opciones, la última). Sirve también para terminar Chaos Squad, pero su texto
// no lo dejaba claro. Durante Chaos Squad se llama "Salir de Pelotón Caos".

#include <cstdint>

namespace so::menu_texts {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::menu_texts
