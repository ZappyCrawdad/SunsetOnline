#pragma once

// Túnel por Steam: el juego cree que sigue en una red local.
//
// El multijugador del juego es de red local: busca partidas con un mensaje a
// todos (multicast) y después habla con la otra PC por TCP y UDP usando su IP.
// Este módulo se pone entre el juego y Windows:
//   * Cada jugador de la sala de Steam recibe una IP inventada (10.77.x.y).
//   * Lo que el juego manda a esa IP (o a la búsqueda de partidas) viaja como
//     mensaje de Steam, que cruza internet y los routers sin abrir puertos.
//   * En la otra PC, el mod entrega el mensaje al juego por la red interna de la
//     propia PC (127.0.0.1) y le dice que vino de la IP inventada.
// Mientras no haya nadie más en la sala, no cambia nada.

#include "core/memory.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace so::steam_tunnel {

struct Peer {
  uint64_t steamId = 0;
  uint32_t realIp = 0;  // La IP de su red local, tal como está en memoria (0 = no la sabemos).
};

// Engancha las funciones de red del juego. Se puede llamar en cada vuelta hasta
// que devuelva true.
bool Install(const memory::Module& exe);

// Quién soy y con quién hablo. Una lista vacía apaga el túnel.
void SetPeers(uint64_t mySteamId, uint32_t myRealIp, const std::vector<Peer>& peers);

bool IsPeer(uint64_t steamId);
bool HasPeers();

// --- Mensajes propios del mod entre las PCs de la sala --------------------------
// Cada tema (topic) es un número; quien se apunta recibe los mensajes de ese tema.
// El aviso llega desde el hilo del túnel, no desde el del juego.
using MessageFn = void (*)(uint64_t from, const uint8_t* data, size_t size);
void OnMessage(uint8_t topic, MessageFn fn);
void SendToAll(uint8_t topic, const void* data, size_t size);

// La IP inventada de un jugador, como texto ("10.77.12.34").
std::string FakeIpText(uint64_t steamId);

}  // namespace so::steam_tunnel
