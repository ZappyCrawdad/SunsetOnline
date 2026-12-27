#pragma once

// Arreglos de errores del propio juego que solo aparecen al jugar en red.
//
// Cada arreglo es una entrada de una tabla (ver game_fixes.cpp): dónde está,
// qué bytes esperamos encontrar y por cuáles los cambiamos. Para añadir otro
// arreglo basta con añadir una entrada.

#include "core/memory.hpp"

#include <vector>

namespace so {

class GameFixes {
 public:
  explicit GameFixes(const memory::Module& exe);

  // Aplica los arreglos pendientes en cuanto el código del juego esté listo.
  void Tick();

 private:
  memory::Module exe_;
  std::vector<bool> done_;
  int ticks_ = 0;
  bool cryptoChecked_ = false;
};

}  // namespace so
