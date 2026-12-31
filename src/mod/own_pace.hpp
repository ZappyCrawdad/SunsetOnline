#pragma once

// Cada quien a su ritmo: en la historia, la misión que hace otro jugador lejos de aquí no
// mueve al jugador de esta PC.
//
// Los guiones de una misión están pensados para un jugador: ponen la escena, funden a
// negro y llevan a TODOS al mismo lugar. Quien andaba lejos veía y escuchaba una escena
// ajena, y aparecía de golpe junto a los demás. A veces la ciudad de allá todavía no
// estaba cargada en su PC, y entonces caía por debajo del mapa.
//
// Si el jugador está cerca, participa como siempre. Si está lejos, esta PC se salta la
// escena, el fundido (ver black_screen) y el teletransporte. El anfitrión no se la puede
// saltar, porque la misión espera a que termine: la deja correr sin él (ver scene_bystander).
//
// De quién es la misión se sabe por sus escenas: es de quien esté cerca de ellas.

#include <cstdint>

namespace so::own_pace {

inline constexpr float kTogetherDistance = 60.0F;  // Metros. Más cerca que esto, juegan juntos.

// ¿Está lejos de los demás? Fuera de la historia en grupo, siempre es que no.
bool Far();

// ¿La misión en marcha es de otro jugador que está lejos de aquí?
bool Apart();

// Con Apart(): el personaje (su referencia) que está haciendo la misión, o 0 si no se sabe.
uint32_t MissionHero();

// La pantalla de una misión se abrió en esta PC: la misión es de este jugador.
void OnMissionStartHere();

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::own_pace
