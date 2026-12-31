#include "mod/scene_voices.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/component.hpp"
#include "game/session.hpp"
#include "mod/own_pace.hpp"

#include <array>
#include <atomic>
#include <cstddef>

namespace so::scene_voices {
namespace {

// Say(voz, frase, ...): un personaje dice algo.
constexpr uintptr_t kSayRva = 0x195C570;
constexpr std::array<uint8_t, 11> kSayExpected{
    0x40, 0x56,                                // push rsi
    0x41, 0x56,                                // push r14
    0x48, 0x81, 0xEC, 0x88, 0x02, 0x00, 0x00,  // sub rsp, 0x288
};
using SayFn = uint64_t (*)(uint8_t* voice, const uint8_t* line, uint64_t unknown1, uint64_t unknown2);
constexpr size_t kVoiceActorOffset = 0x08;

// Casi al final, Say busca el enlace de red del personaje: si lo tiene manda la frase a
// todos, y si no, la dice solo aquí. Para una frase de escena contestamos que no lo tiene.
constexpr uintptr_t kFindLinkCallRva = 0x195C7FB;
constexpr uintptr_t kFindLinkRva = 0x1856290;
using FindLinkFn = void* (*)(const void* handle);

// DialogueTrack(escena, pista, tramo, segundos): la pista de diálogos de una escena.
constexpr uintptr_t kTrackRva = 0x19AB6A0;
constexpr std::array<uint8_t, 11> kTrackExpected{
    0x48, 0x8B, 0xC4,        // mov rax, rsp
    0x4C, 0x89, 0x40, 0x18,  // mov [rax+0x18], r8
    0x48, 0x89, 0x48, 0x08,  // mov [rax+0x08], rcx
};
using TrackFn = void (*)(void* scene, void* track, void* slice, float seconds);

// La mayoría de las frases esperan en una cola y se dicen después de la pista. Se reconocen
// por los datos que traen puestos (como el gesto de la boca), que solo rellena una escena.
constexpr size_t kLineFieldsOffset = 0xB0;
constexpr uint64_t kSceneFields = 0x26000;

constexpr uintptr_t kIsMineRva = 0x17F0D80;        // (actor) -> ¿lo controla esta PC?
constexpr uintptr_t kHeroMovesTypeRva = 0x3B1FC70;  // Solo lo tienen los jugadores.

uintptr_t g_base = 0;
bool g_linkHooked = false;
bool g_sayHooked = false;
bool g_trackHooked = false;
SayFn g_say = nullptr;
TrackFn g_track = nullptr;
std::atomic<bool> g_logged{false};

// Lo que está haciendo este hilo ahora mismo.
thread_local int t_tracks = 0;
thread_local bool t_onlyHere = false;

bool IsSceneLine(const uint8_t* line) {
  return t_tracks > 0 ||
         (line && (*reinterpret_cast<const uint64_t*>(line + kLineFieldsOffset) & kSceneFields) == kSceneFields);
}

// El mío, o el de un invitado lejano cuando esta PC solo deja correr su escena (ver scene_bystander).
bool IsHeroHere(void* actor) {
  return actor && (own_pace::Apart() || reinterpret_cast<bool (*)(void*)>(g_base + kIsMineRva)(actor)) &&
         game::FindComponent(g_base, actor, kHeroMovesTypeRva);
}

uint64_t SayDetour(uint8_t* voice, const uint8_t* line, uint64_t unknown1, uint64_t unknown2) {
  const bool before = t_onlyHere;
  t_onlyHere = IsSceneLine(line) && !game::session::PlayingAlone(g_base) &&
               IsHeroHere(*reinterpret_cast<void**>(voice + kVoiceActorOffset));
  const uint64_t result = g_say(voice, line, unknown1, unknown2);
  t_onlyHere = before;
  return result;
}

void* FindLink(const void* handle) {
  if (t_onlyHere) {
    if (!g_logged.exchange(true)) {
      log::Info("[Voces] Lo que dice tu personaje en una escena se escucha solo en esta PC");
    }
    return nullptr;
  }
  return reinterpret_cast<FindLinkFn>(g_base + kFindLinkRva)(handle);
}

void TrackDetour(void* scene, void* track, void* slice, float seconds) {
  ++t_tracks;
  g_track(scene, track, slice, seconds);
  --t_tracks;
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  if (!g_linkHooked) {
    const auto result =
        hook::RedirectCall(g_base + kFindLinkCallRva, g_base + kFindLinkRva, reinterpret_cast<const void*>(&FindLink));
    g_linkHooked = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Error("[Voces] No pude separar las voces; en las escenas se escuchará también a los demás jugadores");
    }
  }
  if (!g_sayHooked) {
    g_sayHooked = hook::Install("Voces", "lo que dicen los personajes", g_base + kSayRva, kSayExpected, &SayDetour, &g_say);
  }
  if (!g_trackHooked) {
    g_trackHooked = hook::Install("Voces", "diálogos de las escenas", g_base + kTrackRva, kTrackExpected, &TrackDetour, &g_track);
  }
}

}  // namespace so::scene_voices
