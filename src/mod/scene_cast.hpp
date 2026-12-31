#pragma once

// Los personajes de una escena son los mismos en todas las PCs.
//
// Al empezar una escena, el anfitrión le dice a los demás quién hace cada papel, pero
// lo dice con el hueco que ocupa cada personaje en SU memoria. En la otra PC ese hueco
// es de otra cosa, así que un enemigo podía salir convertido en un objeto cualquiera.
//
// Aquí cambiamos esos huecos por un nombre que vale en todas las PCs (el número de los
// archivos de la ciudad o el de red), y cada PC busca a su propio personaje.
//
// Idea y direcciones: Sunset Overdrive Reborn (MIT), ver THIRD-PARTY-NOTICES.md.

#include "game/actors.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace so::scene_cast {

inline constexpr size_t kSceneDataSize = 0x80;
using SceneData = std::array<uint8_t, kSceneDataSize>;

void Init(uintptr_t exeBase);
void Tick();

// Busca en esta PC a los personajes de una escena que llega por la red. Devuelve `data`
// si no hay nada que traducir, o una copia ya traducida, guardada en `copy`.
void* FindCast(void* data, SceneData& copy);

// Los personajes de una escena ya traducida que están en esta PC.
std::vector<game::actors::Actor*> ActorsIn(void* data);

}  // namespace so::scene_cast
