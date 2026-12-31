#pragma once

// Unirse al anfitrión desde el menú principal, sin cargar antes nuestra propia ciudad.
//
// El juego necesita que nuestro personaje ya esté leído, y lo está si venimos de una
// partida. Si no (el juego se acaba de abrir), hay que entrar primero a la nuestra.
// Es lo mismo que hace el juego al aceptar una invitación en plena partida: guarda,
// sale y se une.

#include "core/memory.hpp"

namespace so::direct_join {

void Init(const memory::Module& exe);

// Desde el menú principal, con el anfitrión ya jugando. true: se encarga de entrar, no hagas
// nada más. false: así no se puede (o ya falló); entra primero a tu partida.
bool Follow();

// ¿Está buscando la partida o entrando en ella?
bool Active();

}  // namespace so::direct_join
