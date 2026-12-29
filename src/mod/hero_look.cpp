#include "mod/hero_look.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <array>

namespace so::hero_look {
namespace {

// CrearPersonaje(sistema, jugador, lugar, matriz, bandera): lo ejecuta el anfitrión
// para cada jugador, y lee el cuerpo de la ficha de ese jugador.
constexpr uintptr_t kSpawnHeroRva = 0x1290160;
constexpr std::array<uint8_t, 5> kSpawnHeroExpected{0x4C, 0x89, 0x44, 0x24, 0x18};  // mov [rsp+0x18], r8
using SpawnHeroFn = void (*)(void* system, uint32_t player, void* place, const void* matrix, bool flag);

constexpr uintptr_t kPlayerEntryRva = 0x12A7100;  // (jugador) -> su ficha en la partida, o nullptr
constexpr size_t kEntryBodyOffset = 0x4;          // Con signo: -1 es "sin elegir".

constexpr uintptr_t kPlayerListRva = 0x3539700;
constexpr uintptr_t kLocalPlayerRva = 0x12A8F50;  // (lista, &jugador): el de esta PC

// La partida guardada (perfil) y dónde guarda el cuerpo: "CharacterPreference".
constexpr uintptr_t kProfileRva = 0x12012B0;
constexpr size_t kProfileDataSlot = 0x68 / 8;  // Datos(perfil, 0)
constexpr size_t kCharacterPreferenceOffset = 0x18;

constexpr std::array kBodyNames{"hombre medio", "hombre grande", "mujer delgada", "mujer grande"};

uintptr_t g_exeBase = 0;
bool g_hooked = false;
SpawnHeroFn g_originalSpawnHero = nullptr;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

bool IsValidBody(int body) { return body >= 0 && body < static_cast<int>(kBodyNames.size()); }

const char* BodyName(int body) { return IsValidBody(body) ? kBodyNames[body] : "sin elegir"; }

bool IsLocalPlayer(uint32_t player) {
  uint32_t local = 0;
  GameFunction<void* (*)(void*, uint32_t*)>(kLocalPlayerRva)(reinterpret_cast<void*>(g_exeBase + kPlayerListRva), &local);
  return local != 0 && local == player;
}

// El cuerpo de la partida guardada, o -1 si todavía no hay ninguna cargada.
int SavedBody() {
  void* profile = GameFunction<void* (*)()>(kProfileRva)();
  if (!profile) {
    return -1;
  }
  const auto getData = reinterpret_cast<const uint8_t* (*)(void*, int)>((*static_cast<void***>(profile))[kProfileDataSlot]);
  const uint8_t* data = getData(profile, 0);
  return data ? *reinterpret_cast<const int32_t*>(data + kCharacterPreferenceOffset) : -1;
}

void SpawnHeroDetour(void* system, uint32_t player, void* place, const void* matrix, bool flag) {
  if (uint8_t* entry = GameFunction<uint8_t* (*)(uint32_t)>(kPlayerEntryRva)(player)) {
    auto& body = *reinterpret_cast<int8_t*>(entry + kEntryBodyOffset);
    if (!IsLocalPlayer(player)) {
      log::Info("[Aspecto] Otro jugador aparece con el cuerpo {} ({})", body, BodyName(body));
    } else {
      const int saved = SavedBody();
      const bool wrong = IsValidBody(saved) && saved != body;
      log::Info("[Aspecto] El juego me iba a dar el cuerpo {} ({}); en mi partida es {} ({}){}", body, BodyName(body), saved,
                BodyName(saved), wrong ? ". Lo corrijo" : "");
      if (wrong) {
        body = static_cast<int8_t>(saved);
      }
    }
  }
  g_originalSpawnHero(system, player, place, matrix, flag);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Aspecto", "crear personaje", g_exeBase + kSpawnHeroRva, kSpawnHeroExpected, &SpawnHeroDetour,
                             &g_originalSpawnHero);
  }
}

}  // namespace so::hero_look
