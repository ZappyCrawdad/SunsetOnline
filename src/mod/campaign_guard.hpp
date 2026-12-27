#pragma once

// Protege las misiones de tu campaña mientras juegas Chaos Squad.
//
// Los dos modos comparten el mismo archivo de guardado. Al empezar una partida
// de Chaos Squad le pedimos al juego que escriba el estado de las misiones en
// una memoria nuestra (una "foto"). Después, cada vez que el juego guarda
// durante esa partida, ponemos la foto en lugar del estado actual. Lo demás
// (dinero, armas, ropa) se guarda como siempre.

#include <array>
#include <cstdint>

namespace so::campaign_guard {

// MissionSystem::Save(gestor, flujo): escribe el estado de todas las misiones.
extern const uintptr_t kSaveMissionsRva;
extern const std::array<uint8_t, 10> kSaveMissionsExpected;
void SaveMissionsDetour(void* missionManager, void* stream);
extern void (*g_originalSaveMissions)(void* missionManager, void* stream);

void Init(uintptr_t exeBase);

// Hace la foto. Llamar al empezar Chaos Squad, antes de tocar las misiones.
void Capture(void* missionManager);

// Olvida la foto: empieza una partida normal y se guarda como siempre.
void Release();

}  // namespace so::campaign_guard
