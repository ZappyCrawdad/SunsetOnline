#pragma once

// Prepara las misiones de la ciudad cuando jugamos Chaos Squad.
//
// 1. Reinicia las misiones de Chaos Squad que quedaron a medias en otra ronda.
// 2. Deja "terminada" la parte de la campaña.
//
// Cada misión de la campaña tiene hasta tres versiones de su parte de la
// ciudad: sin empezar, en curso y completada. Al cargar, el juego mira tu
// partida guardada y pone la versión que toca. Si tienes una misión en curso,
// su guion arranca, mueve al jugador y cierra la zona, también en Chaos Squad.
//
// El juego ya sabe evitarlo: al empezar una partida de Chaos Squad da por
// completadas las misiones anteriores. Para eso necesita una lista (el "orden
// de misiones") que se carga aparte. Aquí hacemos lo mismo, pero:
//   - si la lista aún no está cargada, usamos todas las misiones de campaña;
//   - solo cambiamos qué versión de la ciudad se carga. No marcamos misiones
//     como completadas, para no tocar tu progreso guardado.

#include <array>
#include <cstdint>

namespace so::mission_world {

// Los primeros bytes de MissionSystem::OnWorldStart, para instalar el desvío.
extern const uintptr_t kWorldStartRva;
extern const std::array<uint8_t, 7> kWorldStartExpected;

void Init(uintptr_t exeBase);

// Empieza una ronda: el siguiente mundo que se cargue reinicia las misiones de Chaos
// Squad. Algunas misiones (como la de defender a Gumbo) cargan otro mundo a mitad de la
// ronda; ese no es una ronda nueva y las conserva.
void BeginRound();

// Sustituye a MissionSystem::OnWorldStart(gestor).
void WorldStartDetour(void* missionManager);
extern void (*g_originalWorldStart)(void* missionManager);

}  // namespace so::mission_world
