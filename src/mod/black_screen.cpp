#include "mod/black_screen.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/loading_screen.hpp"
#include "game/session.hpp"
#include "mod/challenge_loading.hpp"
#include "mod/frame_events.hpp"
#include "mod/own_pace.hpp"

#include <array>
#include <cstddef>

namespace so::black_screen {
namespace {

// --- El fundido de la pantalla -------------------------------------------------
constexpr uintptr_t kFadeRva = 0x4368D60;  // El objeto del fundido (solo hay uno).
constexpr size_t kToBlackSecondsOffset = 0xBC;
constexpr size_t kFromBlackSecondsOffset = 0xC4;
constexpr size_t kStepSecondsOffset = 0xCC;    // Tiempo que lleva en el paso actual.
constexpr size_t kStepOffset = 0xD0;
constexpr size_t kStepChangedOffset = 0xD5;    // byte: 1 = el paso acaba de empezar.
constexpr int32_t kStepFromBlack = 6;
constexpr int32_t kStepToBlack = 8;
constexpr int32_t kStepStayBlack = 9;

// --- Lo que llega de los guiones de las misiones ---------------------------------
// HandleFadeOut / HandleFadeIn(acción, datos): un guion pide el negro, o pide
// volver a ver la ciudad, aquí o en otra PC. Las dos empiezan igual.
constexpr uintptr_t kScriptFadeOutRva = 0x274B70;
constexpr uintptr_t kScriptFadeInRva = 0x274B40;
constexpr std::array<uint8_t, 9> kScriptFadeExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0xDA,        // mov rbx, rdx
};
// ShowMissionStartUI(gestor, misión): abre la pantalla de la tarea en esta PC.
constexpr uintptr_t kShowMissionStartRva = 0x2CA250;
constexpr std::array<uint8_t, 10> kShowMissionStartExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x6C, 0x24, 0x10,  // mov [rsp+0x10], rbp
};

// Damos este tiempo a la pantalla de la tarea para abrirse antes de quitar el negro.
constexpr float kPatienceSeconds = 1.0f;
constexpr float kChallengePatienceSeconds = 5.0f;
constexpr float kFadeSeconds = 0.3f;
// Un negro que dura más que esto, sin nada en pantalla que lo explique, ya no se va a quitar solo.
constexpr float kStuckSeconds = 8.0f;

// PopupMissionStartUI: la pantalla de la tarea. Su fondo es el negro.
constexpr uintptr_t kMissionStartScreenRva = 0x3C19830;
constexpr size_t kScreenStateOffset = 0x74;
constexpr int32_t kScreenClosed = 1;

using ScriptFadeFn = void (*)(void* action, const void* data);
using ShowMissionStartFn = void (*)(void* missionManager, uint32_t mission);

uintptr_t g_exeBase = 0;
bool g_fadeOutHooked = false;
bool g_fadeInHooked = false;
bool g_showHooked = false;
ScriptFadeFn g_originalScriptFadeOut = nullptr;
ScriptFadeFn g_originalScriptFadeIn = nullptr;
ShowMissionStartFn g_originalShowMissionStart = nullptr;

// Estas funciones corren todas en el hilo del juego.
enum class Darkness {
  None,      // No hay ningún negro que vigilar.
  Waiting,   // Un guion pidió el negro; esperamos a ver para quién es la tarea.
  Mine,      // La tarea se abrió aquí: el negro se queda, es su fondo.
  Released,  // Era para otra PC y ya quitamos el negro.
};
Darkness g_darkness = Darkness::None;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

void StartStep(void* fade, int32_t step, size_t secondsOffset) {
  Field<float>(fade, secondsOffset) = kFadeSeconds;
  Field<float>(fade, kStepSecondsOffset) = 0.0f;
  Field<int32_t>(fade, kStepOffset) = step;
  Field<uint8_t>(fade, kStepChangedOffset) = 1;
}

void ScriptFadeOutDetour(void* action, const void* data) {
  const uint32_t players = game::session::PlayerCount(g_exeBase);
  log::Info("[Pantalla] Un guion funde a negro (jugadores en la partida: {})", players);
  // Sin los otros dos desvíos no sabríamos para quién es el negro.
  const bool canTell = g_originalShowMissionStart && g_originalScriptFadeIn;
  if (canTell && own_pace::Apart()) {
    log::Info("[Pantalla] La misión es de otro jugador que está lejos: su negro no se ve en esta PC");
    g_darkness = Darkness::Released;
    return;
  }
  g_darkness = canTell && players > 1 ? Darkness::Waiting : Darkness::None;
  g_originalScriptFadeOut(action, data);
}

void ScriptFadeInDetour(void* action, const void* data) {
  log::Info("[Pantalla] Un guion quita el negro");
  const bool alreadyVisible = g_darkness == Darkness::Released;
  g_darkness = Darkness::None;
  if (alreadyVisible) {
    return;  // El fundido del juego empieza en negro: aquí se vería como un parpadeo.
  }
  g_originalScriptFadeIn(action, data);
}

void ShowMissionStartDetour(void* missionManager, uint32_t mission) {
  log::Info("[Pantalla] Se abre aquí la pantalla de la tarea 0x{:08X}", mission);
  own_pace::OnMissionStartHere();
  if (g_darkness == Darkness::Released) {
    // Tardó más de lo que esperamos, pero sí era para nosotros.
    log::Info("[Pantalla] La tarea era para esta PC; vuelvo a poner el fondo negro");
    StartStep(reinterpret_cast<void*>(g_exeBase + kFadeRva), kStepToBlack, kToBlackSecondsOffset);
  }
  if (g_darkness != Darkness::None) {
    g_darkness = Darkness::Mine;
  }
  g_originalShowMissionStart(missionManager, mission);
}

// En grupo, el aviso de quitar el negro puede no llegar a todas las PCs.
bool Stuck(void* fade) {
  return Field<int32_t>(fade, kStepOffset) == kStepStayBlack && Field<float>(fade, kStepSecondsOffset) >= kStuckSeconds &&
         Field<int32_t>(reinterpret_cast<void*>(g_exeBase + kMissionStartScreenRva), kScreenStateOffset) <= kScreenClosed &&
         game::loading_screen::Requests(g_exeBase) <= 0 && !challenge_loading::PlayingHere() &&
         !game::session::PlayingAlone(g_exeBase) && !game::session::IsChaosSquad(g_exeBase) &&
         game::IsCurrentMode({g_exeBase}, game::GameMode::Gameplay);
}

void OnFrame() {
  void* fade = reinterpret_cast<void*>(g_exeBase + kFadeRva);
  if (g_darkness != Darkness::Waiting) {
    if (Stuck(fade)) {
      log::Warn("[Pantalla] La pantalla llevaba {:.0f} s en negro sin motivo; la quito", Field<float>(fade, kStepSecondsOffset));
      StartStep(fade, kStepFromBlack, kFromBlackSecondsOffset);
      g_darkness = Darkness::None;
    }
    return;
  }
  if (own_pace::Apart()) {
    // El negro llegó antes que la escena que nos dijo de quién era la misión.
    log::Info("[Pantalla] La misión resultó ser de otro jugador que está lejos; quito el negro en esta PC");
    StartStep(fade, kStepFromBlack, kFromBlackSecondsOffset);
    g_darkness = Darkness::Released;
    return;
  }
  // En un desafío el negro es parte de su escena (por ejemplo, la Defensa
  // Nocturna funde a negro unos 2 s antes de hacerse de noche): esperamos más.
  const bool challenge = challenge_loading::PlayingHere();
  const float patience = challenge ? kChallengePatienceSeconds : kPatienceSeconds;
  if (Field<int32_t>(fade, kStepOffset) == kStepStayBlack && Field<float>(fade, kStepSecondsOffset) >= patience) {
    if (challenge) {
      log::Info("[Pantalla] El negro del desafío no se quita solo; lo quito en esta PC");
    } else {
      log::Info("[Pantalla] Otro jugador está decidiendo una tarea; quito el negro en esta PC");
    }
    StartStep(fade, kStepFromBlack, kFromBlackSecondsOffset);
    g_darkness = Darkness::Released;
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_showHooked) {
    g_showHooked = hook::Install("Pantalla", "abrir la pantalla de la tarea", g_exeBase + kShowMissionStartRva,
                                 kShowMissionStartExpected, &ShowMissionStartDetour, &g_originalShowMissionStart);
  }
  if (!g_fadeOutHooked) {
    g_fadeOutHooked = hook::Install("Pantalla", "fundido a negro de los guiones", g_exeBase + kScriptFadeOutRva,
                                    kScriptFadeExpected, &ScriptFadeOutDetour, &g_originalScriptFadeOut);
  }
  if (!g_fadeInHooked) {
    g_fadeInHooked = hook::Install("Pantalla", "volver del negro de los guiones", g_exeBase + kScriptFadeInRva,
                                   kScriptFadeExpected, &ScriptFadeInDetour, &g_originalScriptFadeIn);
  }
}

}  // namespace so::black_screen
