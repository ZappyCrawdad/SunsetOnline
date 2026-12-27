#pragma once

// Espía de red: apunta en el log cada vez que un módulo (el juego) crea un
// socket, abre un puerto, se conecta o envía/recibe datos. No cambia nada: cada
// función nuestra llama a la original de Windows y devuelve su resultado.

#include "core/memory.hpp"

#include <string>

namespace so::winsock_spy {

// `label` es el nombre que aparece en el log ("Sunset.exe").
// Devuelve cuántas funciones de red quedaron enganchadas. Se puede llamar
// otra vez sin peligro: lo ya enganchado no se toca.
int Install(const memory::Module& target, std::string label);

}  // namespace so::winsock_spy
