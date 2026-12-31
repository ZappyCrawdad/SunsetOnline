#include "mod/scene_bystander.hpp"

#include "core/byte_patch.hpp"
#include "core/log.hpp"
#include "game/session.hpp"
#include "mod/own_pace.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace so::scene_bystander {
namespace {

// --- El reparto -----------------------------------------------------------------
// FillHeroes(tabla): los jugadores que pueden salir en la escena. El papel de protagonista es
// para `local`, y el juego pide esta lista justo antes de repartir los papeles.
constexpr uintptr_t kFillHeroesSlotRva = 0x44E6B88;
constexpr uintptr_t kFillHeroesRva = 0x623FE0;
struct Heroes {
  struct Entry {
    uint32_t hero;  // Su referencia.
    uint32_t nameHash;
    uint32_t body;
    bool local;
  };
  std::array<Entry, 4> players;
  std::array<Entry, 4> heads;
  int32_t local;  // Cuál de ellos es el de esta PC, o -1.
  int32_t count;
};
static_assert(sizeof(Heroes::Entry) == 0x10 && offsetof(Heroes, local) == 0x80 && offsetof(Heroes, count) == 0x84);
using FillHeroesFn = void (*)(Heroes* heroes);

// --- La cámara --------------------------------------------------------------------
// CinematicCameraComponent::OnEnable(cámara): le da la cámara de la escena al jugador. Al
// terminar, el juego ya cuenta con que pueda no haberla dado.
constexpr uintptr_t kEnableCameraSlotRva = 0x24DC678 + 14 * sizeof(void*);
constexpr uintptr_t kEnableCameraRva = 0x61F870;
using EnableCameraFn = void (*)(void* camera);

uintptr_t g_base = 0;
bool g_heroesDone = false;
bool g_cameraDone = false;

// En un invitado la escena ajena ni siquiera se crea.
bool Bystander() { return own_pace::Apart() && game::session::IsHost(g_base); }

void FillHeroesDetour(Heroes* heroes) {
  reinterpret_cast<FillHeroesFn>(g_base + kFillHeroesRva)(heroes);
  if (!Bystander()) {
    return;
  }
  const uint32_t star = own_pace::MissionHero();
  int32_t chosen = -1;
  for (int32_t i = 0; i < std::min<int32_t>(heroes->count, static_cast<int32_t>(heroes->players.size())); ++i) {
    const Heroes::Entry& player = heroes->players[i];
    if (!player.local && (chosen < 0 || player.hero == star)) {
      chosen = i;
    }
  }
  if (chosen >= 0) {
    heroes->local = chosen;
    log::Info("[Escena] La escena es del jugador {}: mi personaje se queda fuera", chosen + 1);
  }
}

void EnableCameraDetour(void* camera) {
  if (Bystander()) {
    log::Info("[Escena] Conservo mi cámara durante la escena de otro jugador");
    return;
  }
  reinterpret_cast<EnableCameraFn>(g_base + kEnableCameraRva)(camera);
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool Replace(uintptr_t slot, uintptr_t original, const void* replacement, const char* what) {
  const auto result = hook::ReplaceFunctionPointer(g_base + slot, g_base + original, reinterpret_cast<uintptr_t>(replacement));
  if (result == hook::PatchResult::Failed) {
    log::Error("[Escena] No pude cambiar {}; el anfitrión verá las escenas de los invitados", what);
  }
  return result != hook::PatchResult::NotReady;
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  g_heroesDone = g_heroesDone || Replace(kFillHeroesSlotRva, kFillHeroesRva, reinterpret_cast<const void*>(&FillHeroesDetour),
                                         "el reparto de las escenas");
  g_cameraDone = g_cameraDone || Replace(kEnableCameraSlotRva, kEnableCameraRva,
                                         reinterpret_cast<const void*>(&EnableCameraDetour), "la cámara de las escenas");
}

}  // namespace so::scene_bystander
