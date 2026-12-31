#pragma once

// Alejarse no hace fracasar la misión de los demás: basta con que un jugador siga cerca.

#include <cstdint>

namespace so::mission_limits {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::mission_limits
