#pragma once

// Evita que una PC se quede en negro mientras otra decide sobre una tarea.
//
// Al hablar con quien da una tarea, el guion del juego funde la pantalla a
// negro y luego muestra "Hacer ahora / Guardar para luego". El negro se manda a
// todas las PCs, pero la pantalla de la tarea solo se abre en la del jugador que
// habló. Las demás se quedaban a oscuras hasta que ese jugador respondía.
//
// Aquí, si el negro termina y la tarea no se abre en esta PC, volvemos a mostrar
// la ciudad con el mismo fundido del juego.

#include <cstdint>

namespace so::black_screen {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::black_screen
