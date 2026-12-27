#pragma once

// Sonda de depuración: unos segundos después de entrar a jugar, recorre las
// variables globales de Sunset.exe buscando punteros a objetos cuyas clases
// nos interesan (GameManager*, RiotSquad*, Mission*) y las escribe en el log.
// Así comparamos qué "gestor de partida" tiene cada PC sin un depurador.

#include "core/memory.hpp"

#include <cstdint>

namespace so {

class ClassProbe {
 public:
  explicit ClassProbe(const memory::Module& exe);
  void Tick();

 private:
  void Scan() const;

  memory::Module exe_;
  bool wasInGameplay_ = false;
  int ticksInGameplay_ = 0;
  bool scanned_ = false;
};

}  // namespace so
