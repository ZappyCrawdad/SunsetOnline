#include "mod/scene_voices.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"
#include "mod/own_pace.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <set>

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

// --- Lo que se dice lejos -----------------------------------------------------------
// SayHere(voz, turno): dice una frase en esta PC, tanto si es de aquí como si llega de otra. No
// se puede saltar: el guion de una misión espera a que la frase termine. La dejamos correr en silencio.
constexpr uintptr_t kSayHereRva = 0x195CEB0;
constexpr std::array<uintptr_t, 2> kSayHereCallsRva{0x195C879, 0x195D924};
using SayHereFn = void (*)(uint8_t* voice, uint32_t slot);

// ShowSubtitle(subtítulos, personaje, frase, importante, extra)
constexpr uintptr_t kShowSubtitleRva = 0x1929D90;
constexpr uintptr_t kShowSubtitleCallRva = 0x195D7CB;
using ShowSubtitleFn = void (*)(void* subtitles, uint32_t actor, uint32_t line, bool important, uint32_t extra);

// PostEvent(sonido, emisor, ...) de Wwise, el motor de sonido. El juego lo llama por número o por nombre.
constexpr uintptr_t kPostByIdRva = 0x22A6F80;
constexpr uintptr_t kPostByIdCallRva = 0x1864BB7;
constexpr uintptr_t kPostByNameRva = 0x22A7160;
constexpr uintptr_t kPostByNameCallRva = 0x1864C14;
template <class Sound>
using PostFn = uint32_t (*)(Sound sound, uint64_t emitter, uint32_t flags, void* callback, void* cookie, uint32_t externals,
                            void* sources, uint32_t playing);
constexpr uintptr_t kSetVolumeRva = 0x22A9A30;  // SetGameObjectOutputBusVolume(emisor, volumen)

uintptr_t g_base = 0;
bool g_linkHooked = false;
bool g_sayHooked = false;
bool g_trackHooked = false;
bool g_farHooked = false;
SayFn g_say = nullptr;
TrackFn g_track = nullptr;
std::atomic<bool> g_logged{false};
std::set<uint64_t> g_muted;  // Emisores en silencio. Solo en el hilo del juego.

// Lo que está haciendo este hilo ahora mismo.
thread_local int t_tracks = 0;
thread_local bool t_onlyHere = false;
thread_local bool t_silent = false;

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

// ¿Lo dice alguien que está lejos, durante la misión de otro?
bool TooFarToHear(const uint8_t* voice) {
  const auto* actor = *reinterpret_cast<const game::actors::Actor* const*>(voice + kVoiceActorOffset);
  const auto me = own_pace::Apart() && actor && actor->model ? guest_world::MyPosition() : std::nullopt;
  if (!me) {
    return false;
  }
  const float* place = game::actors::PositionOf(actor);
  return std::hypot(place[0] - (*me)[0], place[1] - (*me)[1], place[2] - (*me)[2]) > own_pace::kTogetherDistance;
}

void SayHere(uint8_t* voice, uint32_t slot) {
  const bool before = t_silent;
  t_silent = TooFarToHear(voice);
  reinterpret_cast<SayHereFn>(g_base + kSayHereRva)(voice, slot);
  t_silent = before;
}

void ShowSubtitle(void* subtitles, uint32_t actor, uint32_t line, bool important, uint32_t extra) {
  if (!t_silent) {
    reinterpret_cast<ShowSubtitleFn>(g_base + kShowSubtitleRva)(subtitles, actor, line, important, extra);
  }
}

void SetVolume(uint64_t emitter, float volume) {
  reinterpret_cast<int (*)(uint64_t, float)>(g_base + kSetVolumeRva)(emitter, volume);
}

template <class Sound, uintptr_t kPostRva>
uint32_t Post(Sound sound, uint64_t emitter, uint32_t flags, void* callback, void* cookie, uint32_t externals, void* sources,
              uint32_t playing) {
  if (t_silent && g_muted.insert(emitter).second) {
    log::Info("[Voces] Alguien habla lejos, en la misión de otro jugador: no se escucha en esta PC");
    SetVolume(emitter, 0.0F);
  }
  return reinterpret_cast<PostFn<Sound>>(g_base + kPostRva)(sound, emitter, flags, callback, cookie, externals, sources, playing);
}

// Al acercarse, o al terminar la misión del otro, todos se vuelven a escuchar.
void OnFrame() {
  if (!g_muted.empty() && !own_pace::Apart()) {
    for (const uint64_t emitter : g_muted) {
      SetVolume(emitter, 1.0F);
    }
    g_muted.clear();
  }
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool Redirect(uintptr_t call, uintptr_t target, const void* replacement) {
  const auto result = hook::RedirectCall(g_base + call, g_base + target, replacement);
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Voces] No pude vigilar las voces lejanas (+0x{:X})", call);
  }
  return result != hook::CallHookResult::NotReady;
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_linkHooked) {
    const auto result =
        hook::RedirectCall(g_base + kFindLinkCallRva, g_base + kFindLinkRva, reinterpret_cast<const void*>(&FindLink));
    g_linkHooked = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Error("[Voces] No pude separar las voces; en las escenas se escuchará también a los demás jugadores");
    }
  }
  if (!g_farHooked) {
    // Todas están en el mismo código: si una ya se puede leer, las demás también.
    g_farHooked = Redirect(kShowSubtitleCallRva, kShowSubtitleRva, reinterpret_cast<const void*>(&ShowSubtitle)) &&
                  Redirect(kPostByIdCallRva, kPostByIdRva, reinterpret_cast<const void*>(&Post<uint32_t, kPostByIdRva>)) &&
                  Redirect(kPostByNameCallRva, kPostByNameRva, reinterpret_cast<const void*>(&Post<const char*, kPostByNameRva>)) &&
                  Redirect(kSayHereCallsRva[0], kSayHereRva, reinterpret_cast<const void*>(&SayHere)) &&
                  Redirect(kSayHereCallsRva[1], kSayHereRva, reinterpret_cast<const void*>(&SayHere));
  }
  if (!g_sayHooked) {
    g_sayHooked = hook::Install("Voces", "lo que dicen los personajes", g_base + kSayRva, kSayExpected, &SayDetour, &g_say);
  }
  if (!g_trackHooked) {
    g_trackHooked = hook::Install("Voces", "diálogos de las escenas", g_base + kTrackRva, kTrackExpected, &TrackDetour, &g_track);
  }
}

}  // namespace so::scene_voices
