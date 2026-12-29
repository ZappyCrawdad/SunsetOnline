#include "mod/hero_look.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "mod/frame_events.hpp"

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

// La partida guardada (perfil). Tiene DOS fichas de personaje: la de la campaña y
// otra para Chaos Squad. Datos(perfil, campaña) da la de la campaña si se le pide
// (true) y, si no, la del modo actual. Solo la de la campaña se guarda en el disco.
constexpr uintptr_t kProfileRva = 0x12012B0;
constexpr size_t kProfileDataSlot = 0x68 / 8;
using ProfileDataFn = uint8_t* (*)(void* profile, bool campaign);
constexpr size_t kCharacterPreferenceOffset = 0x18;  // int32: el cuerpo elegido.

// Al terminar de leer una partida, el juego apunta aquí el cuerpo que va a pedir.
constexpr uintptr_t kRequestedBodyRva = 0x351D808;  // int32, jugador local 0.

// PartidaLeída(tipo, usuario, error, ?, sala): el juego la llama al acabar de leer.
constexpr uintptr_t kSaveLoadedRva = 0x2BA5E0;
constexpr std::array<uint8_t, 6> kSaveLoadedExpected{
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
};
using SaveLoadedFn = void (*)(int type, int user, int error, void* unknown, void* lobby);

constexpr std::array kBodyNames{"hombre medio", "hombre grande", "mujer delgada", "mujer grande"};

uintptr_t g_exeBase = 0;
bool g_spawnHooked = false;
bool g_loadHooked = false;
SpawnHeroFn g_originalSpawnHero = nullptr;
SaveLoadedFn g_originalSaveLoaded = nullptr;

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

int32_t* BodyField(bool campaign) {
  void* profile = GameFunction<void* (*)()>(kProfileRva)();
  if (!profile) {
    return nullptr;
  }
  uint8_t* data = reinterpret_cast<ProfileDataFn>((*static_cast<void***>(profile))[kProfileDataSlot])(profile, campaign);
  return data ? reinterpret_cast<int32_t*>(data + kCharacterPreferenceOffset) : nullptr;
}

// Copia el cuerpo de la ficha de la campaña a la del modo actual, y lo devuelve
// (-1 si todavía no hay ninguna partida). En la campaña las dos son la misma.
int UseCampaignBody() {
  const int32_t* campaign = BodyField(true);
  int32_t* current = BodyField(false);
  if (!campaign || !current || !IsValidBody(*campaign)) {
    return -1;
  }
  if (*current != *campaign) {
    log::Info("[Aspecto] La ficha de este modo tenía el cuerpo {} ({}); le pongo el de tu campaña: {} ({})", *current,
              BodyName(*current), *campaign, BodyName(*campaign));
    *current = *campaign;
  }
  return *campaign;
}

void SaveLoadedDetour(int type, int user, int error, void* unknown, void* lobby) {
  if (error == 0) {
    log::Info("[Aspecto] Partida leída con el cuerpo {}", BodyName(UseCampaignBody()));
  } else {
    // Normal: el juego también busca partidas que no tienes, como la de Chaos Squad.
    log::Info("[Partidas] Otra partida que el juego buscó y no leyó (tipo {}, usuario {}, error {})", type, user, error);
  }
  g_originalSaveLoaded(type, user, error, unknown, lobby);
}

void SpawnHeroDetour(void* system, uint32_t player, void* place, const void* matrix, bool flag) {
  if (uint8_t* entry = GameFunction<uint8_t* (*)(uint32_t)>(kPlayerEntryRva)(player)) {
    auto& body = *reinterpret_cast<int8_t*>(entry + kEntryBodyOffset);
    if (!IsLocalPlayer(player)) {
      log::Info("[Aspecto] Otro jugador aparece con el cuerpo {} ({})", body, BodyName(body));
    } else {
      const int saved = UseCampaignBody();
      const bool wrong = IsValidBody(saved) && saved != body;
      log::Info("[Aspecto] El juego me iba a dar el cuerpo {} ({}); en mi campaña es {} ({}){}", body, BodyName(body), saved,
                BodyName(saved), wrong ? ". Lo corrijo" : "");
      if (wrong) {
        body = static_cast<int8_t>(saved);
        *reinterpret_cast<int32_t*>(g_exeBase + kRequestedBodyRva) = saved;
      }
    }
  }
  g_originalSpawnHero(system, player, place, matrix, flag);
}

// En la PC del invitado, el personaje lo crea el anfitrión y SpawnHeroDetour no se
// ejecuta. Por eso revisamos las fichas en cada fotograma: solo compara dos números.
void OnFrame() { UseCampaignBody(); }

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_loadHooked) {
    g_loadHooked = hook::Install("Aspecto", "partida leída", g_exeBase + kSaveLoadedRva, kSaveLoadedExpected,
                                 &SaveLoadedDetour, &g_originalSaveLoaded);
  }
  if (!g_spawnHooked) {
    g_spawnHooked = hook::Install("Aspecto", "crear personaje", g_exeBase + kSpawnHeroRva, kSpawnHeroExpected,
                                  &SpawnHeroDetour, &g_originalSpawnHero);
  }
}

}  // namespace so::hero_look
