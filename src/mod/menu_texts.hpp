#pragma once

// Cambia algunos textos de los menús mientras se juega Chaos Squad, y pone los nuestros.
//
// El menú de pausa ya tiene una opción que vuelve al menú principal (en
// Opciones, la última). Sirve también para terminar Chaos Squad, pero su texto
// no lo dejaba claro. Durante Chaos Squad se llama "Salir de Pelotón Caos".

#include <cstdint>
#include <string>

namespace so::menu_texts {

// Un texto nuestro que cambia según lo que elige el jugador.
using TextFn = std::string (*)(bool spanish);

void Init(uintptr_t exeBase);
void Register(std::string key, TextFn text);  // Usar antes del primer Tick.
void Tick();

bool InSpanish();  // ¿El juego está en español? En el hilo del juego.

}  // namespace so::menu_texts
