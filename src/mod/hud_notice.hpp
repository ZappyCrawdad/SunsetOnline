#pragma once

// Un aviso corto en la partida, con el mismo cartel que usa el juego para Pelotón Caos.

#include <cstdint>
#include <functional>
#include <string>

namespace so::hud_notice {

struct Notice {
  std::string title;
  std::string text;
};
using NoticeFn = std::function<Notice(bool spanish)>;

void Init(uintptr_t exeBase);

// Sale en cuanto el jugador esté en la partida y sin la sala encima. Desde cualquier hilo.
// Si hay varios, el juego los enseña uno tras otro.
void Show(NoticeFn notice);

}  // namespace so::hud_notice
