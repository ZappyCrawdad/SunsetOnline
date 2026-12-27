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

// Para otro módulo que quiera ponerse entre el espía y Windows: desde ahora el
// espía llama a `next` en vez de a la función `name` de Windows. Devuelve la que
// llamaba antes (que `next` debe llamar), o nullptr si el espía no la enganchó.
void* SwapNext(const char* name, void* next);

}  // namespace so::winsock_spy
