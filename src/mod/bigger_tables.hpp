#pragma once

// Agranda las tablas de tamaño fijo del juego (objetos, componentes, actores...).
//
// El juego reserva esas tablas una sola vez, al arrancar, con sitio para la ciudad que
// rodea a UN jugador. Si los jugadores se separan, el anfitrión necesita la ciudad de todos:
// las tablas se llenaban y el juego se cerraba. El propio juego trae otra configuración,
// para sus servidores, con tablas 6 veces más grandes; nosotros duplicamos casi todas.

#include <cstdint>

namespace so::bigger_tables {

// Llamar cuanto antes: espera en su propio hilo a que el código esté descifrado y se
// adelanta al arranque del motor.
void Init(uintptr_t exeBase);

bool Enlarged();

// Cuánto se usa la tabla más llena, en porcentaje, y cuál es. Solo con el motor ya en marcha.
struct Fullest {
  const char* name;
  uint32_t used;
  uint32_t capacity;
  int percent;
};
Fullest FindFullest(uintptr_t exeBase);

}  // namespace so::bigger_tables
