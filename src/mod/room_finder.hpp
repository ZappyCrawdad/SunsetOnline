#pragma once

// Busca partidas en la red local con el buscador LAN del juego (el mismo que
// usa la pantalla GUI::FindGameUI) y guarda la primera que encuentra.
//
// Solo puede haber una búsqueda a la vez: el juego avisa a una función suelta
// (callback), así que el resultado vive en variables compartidas.

#include "core/memory.hpp"
#include "game/net_info.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace so::room_finder {

using Room = std::array<uint8_t, game::net::kRoomInfoSize>;

// Pide al juego que empiece a buscar. false si no se pudo (por ejemplo, si
// falta -lan y el buscador no existe).
bool Start(const memory::Module& exe);

bool Finished();
int RoomsFound();

// La primera partida encontrada en la última búsqueda, si hubo alguna.
std::optional<Room> FirstRoom();

}  // namespace so::room_finder
