#pragma once

// Misiones que empieza un invitado.
//
// Los guiones de las misiones solo corren en la PC del anfitrión, y dan por hecho que quien
// habla con el personaje de la misión es él. Por eso, cuando un invitado lejano la empezaba:
//   * La pantalla de la misión se abría en la PC del anfitrión. Ahora la mandamos a la del
//     invitado, y cuando acepta le avisamos al anfitrión, para que su guion continúe.
//   * "Abandonar misión" no hacía nada, porque el juego solo le hace caso al anfitrión. Ahora
//     el invitado se lo pide.
//
// Los avisos viajan por la sala de Steam (ver steam_tunnel).

#include <cstdint>

namespace so::guest_missions {

void Init(uintptr_t exeBase);
void Tick();

}  // namespace so::guest_missions
