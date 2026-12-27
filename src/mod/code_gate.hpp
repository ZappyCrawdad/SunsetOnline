#pragma once

// Espera a que el código del juego esté completo antes de cambiarlo.
//
// Sunset.exe viene cifrado: al abrirse, se descifra en memoria de principio a
// fin. Si instalamos los desvíos mientras tanto, cambiamos código a medio
// preparar. Por eso miramos un trozo del final: cuando ya se puede leer, el
// resto también está listo.

#include "core/memory.hpp"

namespace so {

class CodeGate {
 public:
  explicit CodeGate(const memory::Module& exe) : exe_(exe) {}

  // Se llama una vez por vuelta. Devuelve true cuando ya se puede cambiar código.
  bool Tick();

 private:
  memory::Module exe_;
  int ticks_ = 0;
  bool endReadable_ = false;
  bool open_ = false;
};

}  // namespace so
