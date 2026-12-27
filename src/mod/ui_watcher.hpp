#pragma once

// Vigila la pila de pantallas del menú (la interfaz del juego) y escribe en el
// log qué pantallas hay cada vez que cambia. Sirve para comparar lo que tiene
// el anfitrión con lo que tiene el invitado (que entra sin pasar por el menú).

#include "core/memory.hpp"

#include <string>

namespace so {

class UiWatcher {
 public:
  explicit UiWatcher(const memory::Module& exe);
  void Tick();

 private:
  std::string Describe() const;

  memory::Module exe_;
  std::string last_;
};

}  // namespace so
