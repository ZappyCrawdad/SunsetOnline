#pragma once

// Vigilante de congelamientos: escribe en el log dónde está cada hilo del
// juego (crash::ReportAllThreads) sin que haga falta pulsar ninguna tecla.
//  - Si Windows marca la ventana del juego como "No responde".
//  - Si el bucle principal del propio mod deja de avanzar.
// Ctrl + F12 sigue funcionando para pedir un informe a mano.

#include "core/memory.hpp"

#include <atomic>
#include <cstdint>

namespace so {

class HangWatcher {
 public:
  // heartbeat: contador que el bucle principal del mod sube en cada vuelta;
  // si deja de subir, el propio mod está bloqueado y también lo informamos.
  HangWatcher(const memory::Module& exe, int tickMs, const std::atomic<uint32_t>* heartbeat);
  void Tick();

 private:
  memory::Module exe_;
  int tickMs_;
  int msHung_ = 0;
  bool hungReported_ = false;
  bool dumpWritten_ = false;
  bool keyWasDown_ = false;
  const std::atomic<uint32_t>* heartbeat_;
  uint32_t lastHeartbeat_ = 0;
  int msWithoutHeartbeat_ = 0;
  bool loopStuckReported_ = false;
};

}  // namespace so
