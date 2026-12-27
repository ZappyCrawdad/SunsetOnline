#pragma once

// Preguntas sencillas sobre la partida en red que está en marcha.

#include "core/memory.hpp"
#include "game/net_info.hpp"

namespace so::game::session {

// Cuántas PCs más hay conectadas a la partida (0 = jugamos solos).
inline uint32_t PeerCount(uintptr_t exeBase) {
  const auto gameNet = memory::SafeRead<uintptr_t>(exeBase + net::kGameNetRva).value_or(0);
  const auto session = gameNet ? memory::SafeRead<uintptr_t>(gameNet + net::kGameNetSessionOffset).value_or(0) : 0;
  return session ? memory::SafeRead<uint32_t>(session + net::kSessionPeerCountOffset).value_or(0) : 0;
}

}  // namespace so::game::session
