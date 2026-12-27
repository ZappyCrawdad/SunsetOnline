#pragma once

// Lee el estado de las misiones del juego sin cambiar nada.
//
// El juego tiene un "gestor de misiones" con la lista de misiones de la ciudad
// y, aparte, el estado de cada una: sin empezar, en curso o completada.

#include "core/memory.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace so::game::missions {

enum class State : int32_t { NotStarted = 0, Active = 1, Completed = 2 };

struct Mission {
  std::string name;  // Nombre interno del guion.
  State state = State::NotStarted;
  bool operator==(const Mission&) const = default;
};

struct Snapshot {
  // Al unirse a otra partida, el juego usa una lista de estados aparte y deja
  // la de tu partida guardada como estaba.
  bool usingOwnStates = true;
  std::vector<Mission> missions;
  bool operator==(const Snapshot&) const = default;
};

// Vacío (sin misiones) si el juego aún no las ha cargado.
Snapshot Read(const memory::Module& exe);

// Coleccionables: siempre están en curso y no dicen nada del avance.
bool IsCollectible(const Mission& mission);

}  // namespace so::game::missions
