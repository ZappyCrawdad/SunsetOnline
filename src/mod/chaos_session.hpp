#pragma once

// Recuerda si el jugador quiere Chaos Squad y si la partida actual lo es.
// Los demás módulos preguntan aquí en vez de guardar cada uno su copia.

namespace so::chaos_session {

// enabled: chaos_squad = 1 en el .ini.
void Init(bool enabled);
bool Enabled();

// El jugador empezó Pelotón Caos desde su sala / eligió otra opción del menú principal.
void Request();
bool Starting();  // Está pedido, o se está cambiando a él desde la pausa, y aún no empieza.
void CancelRequest();
// Devuelve si estaba pedido y lo borra: cada petición vale para una partida.
bool TakeRequest();

// La partida en marcha es de Chaos Squad.
void SetActive(bool active);
bool Active();

// Cambiar de modo desde la pausa: el juego sale al menú principal y ahí el mod
// empieza el modo pedido.
enum class Mode { None, Campaign, ChaosSquad };
void RequestSwitch(Mode mode);
bool SwitchPending();
Mode TakeSwitch();  // Devuelve lo pedido y lo borra.

}  // namespace so::chaos_session
