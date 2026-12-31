#pragma once

// Las teclas X (invitar) y L (dejar el grupo) de la sala de Pelotón Caos.
//
// Los menús no reciben el teclado tal cual: el juego traduce unas pocas teclas (flechas, WASD,
// Enter, Espacio, Retroceso y Esc) a botones del control. Los botones X y Y no tienen ninguna
// tecla, así que aquí las leemos y le mandamos al menú lo mismo que mandaría el control.

#include <cstdint>

namespace so::lobby_keys {

void Init(uintptr_t exeBase);
void Update(bool lobbyActive);  // En cada fotograma, en el hilo del juego.

}  // namespace so::lobby_keys
