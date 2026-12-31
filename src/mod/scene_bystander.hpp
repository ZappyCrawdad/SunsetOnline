#pragma once

// El anfitrión deja correr una escena sin meterse en ella.
//
// Cuando un invitado lejano hace una misión (ver own_pace), su escena también tiene que
// existir en la PC del anfitrión, porque la misión espera a que termine. Pero el juego
// metía ahí a su personaje y le cambiaba la cámara. Aquí:
//   * el papel de protagonista lo hace el personaje del invitado;
//   * el anfitrión conserva su cámara. De su interfaz y sus controles se ocupa player_freedom.

#include <cstdint>

namespace so::scene_bystander {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::scene_bystander
