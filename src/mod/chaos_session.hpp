#pragma once

// Recuerda si el jugador quiere Chaos Squad y si la partida actual lo es.
// Los demás módulos preguntan aquí en vez de guardar cada uno su copia.

#include <optional>

namespace so::chaos_session {

// Las formas de jugar que ofrece el menú. Las tres usan una partida de tipo
// "Chaos Squad", que es la única que admite varios jugadores.
enum class Mode {
  ChaosSquad,    // Misiones al azar y, al final, la defensa nocturna.
  OpenWorld,     // La ciudad, sin misiones de Chaos Squad.
  NightDefense,  // Directo a la defensa nocturna (proteger las tinas).
};
const char* ModeName(Mode mode);

// enabled: chaos_squad = 1 en el .ini.
void Init(bool enabled);
bool Enabled();

// El jugador eligió uno de esos modos / otra opción del menú principal.
void Request(Mode mode);
void CancelRequest();
// Devuelve el modo pedido y lo borra: cada petición vale para una partida.
std::optional<Mode> TakeRequest();

// La partida en marcha: su modo, o nada si es la campaña.
void SetActive(std::optional<Mode> mode);
bool Active();
bool Playing(Mode mode);

}  // namespace so::chaos_session
