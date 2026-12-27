#pragma once

// Vigila el estado de la red del juego (g_netConfig y el buscador LAN) y lo
// apunta en el log cada vez que cambia. Solo lee memoria.

#include "core/memory.hpp"

#include <array>
#include <cstdint>

namespace so {

class NetWatcher {
 public:
  explicit NetWatcher(const memory::Module& exe);
  void Tick();

 private:
  struct Snapshot {
    std::array<uint8_t, 0x20> config{};
    uintptr_t roomListLan = 0;
    uint32_t roomListSearching = 0;  // != 0 mientras el buscador LAN busca.
    uint32_t roomListHosts = 0;      // Partidas propias que el buscador anuncia.
    uintptr_t gameNet = 0;
    uint32_t gameNetState = 0;
    uint16_t gameNetMode = 0;        // Ver kGameNetModeOffset en net_info.hpp.
    uintptr_t session = 0;           // Sesión de red del GameNet (0 = ninguna).
    uint32_t sessionPeers = 0;
    uint32_t sessionFlags = 0;
    std::array<uintptr_t, 2> advertised{};  // Sesiones que anuncia el buscador LAN.
    bool valid = false;

    bool operator==(const Snapshot&) const = default;
  };

  Snapshot Read() const;
  static void Report(const Snapshot& snapshot);

  memory::Module exe_;
  Snapshot last_;
};

}  // namespace so
