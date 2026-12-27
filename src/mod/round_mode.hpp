#pragma once

// Hace que el "director" de Chaos Squad juegue el modo elegido en el menú.
//
// El director normal elige una misión al azar, luego otra... y al final la
// defensa nocturna. En vez de escribir otro director, lo mandamos al paso que
// nos interesa justo cuando iba a preparar la ronda:
// - Mundo abierto: al paso "misión en curso", pero sin misión.
// - Defensa Nocturna: al paso que empieza la defensa nocturna.

#include <cstdint>

namespace so::round_mode {

void Init(uintptr_t exeBase);
void Tick();

// Se llama mientras el director está en el paso "preparar ronda". Devuelve true
// si de este modo nos encargamos aquí (aunque todavía haya que esperar a que el
// juego esté listo); false si el director debe seguir como siempre.
bool TakeOver(void* manager);

}  // namespace so::round_mode
