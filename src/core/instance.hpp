#pragma once

// Número de esta copia del juego en el PC: 1 para la primera que se abre, 2
// para la segunda... Sirve para probar el multijugador con dos copias del
// juego en el mismo PC sin que escriban en el mismo log.

namespace so::instance {

// Se calcula la primera vez que se llama y no cambia después. El número queda
// reservado hasta que el juego se cierra.
int Number();

}  // namespace so::instance
