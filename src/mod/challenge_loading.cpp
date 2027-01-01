#include "mod/challenge_loading.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/scaleform.hpp"
#include "game/session.hpp"
#include "mod/challenge_players.hpp"
#include "mod/frame_events.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <map>
#include <string>
#include <format>

namespace so::challenge_loading {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// --- El desafío ------------------------------------------------------------------
// ChallengeTracker::UpdateFirst(desafío, segundos): cada fotograma mientras exista.
constexpr uintptr_t kUpdateRva = 0x63A1E0;
constexpr std::array<uint8_t, 12> kUpdateExpected{
    0x48, 0x8B, 0xC4,                          // mov rax, rsp
    0x55,                                      // push rbp
    0x57,                                      // push rdi
    0x48, 0x8D, 0xA8, 0x08, 0xFE, 0xFF, 0xFF,  // lea rbp, [rax-0x1F8]
};
constexpr size_t kPhaseOffset = 0x70;
constexpr size_t kHoldsLoadScreenOffset = 0x118;  // > 0: este desafío tiene puesta la pantalla de carga.
constexpr int32_t kPhasePrompt = 5;               // Ya cargó y espera "Aceptar / Rechazar".
constexpr int32_t kPhaseRunning = 7;              // En juego.
constexpr int32_t kPhaseTravel = 4;               // Los jugadores van al punto de inicio.
constexpr size_t kChallengeIdOffset = 0x64;
constexpr size_t kInChargeSlot = 0x30 / 8;
// Lo que hace el juego cuando el jugador llegó al punto de inicio: pasar a la fase 5.
constexpr uintptr_t kAdvanceToPromptRva = 0x63A000;
constexpr auto kTravelPatience = 10s;
constexpr int32_t kPhaseOver = 8;     // Terminó (ganado o perdido).
constexpr int32_t kPhaseResults = 9;  // Pantalla de resultados.
// Si lo eligió otro jugador, pasar de "terminó" a "resultados" también depende
// de un aviso que solo ocurre en su PC. Cuando lo elige el anfitrión tarda 0,02 s.
constexpr auto kOverPatience = 1500ms;

// Cambiar la fase de un desafío como lo hace el juego: un mensaje de red que
// escribe el campo 0 (la fase) del objeto compartido del desafío.
constexpr uintptr_t kNetObjectOfRva = 0x1856290;   // (desafío + 0x14) -> objeto de red.
constexpr uintptr_t kNetWriteBeginRva = 0x1854DA0;  // (mensaje, objeto de red)
constexpr uintptr_t kNetWriteFieldRva = 0x18551F0;  // (mensaje, campo, &valor, tamaño)
constexpr uintptr_t kNetWriteEndRva = 0x1855070;    // (mensaje)
constexpr size_t kNetObjectIdOffset = 0x14;
constexpr size_t kNetMessageSize = 0x240;
constexpr size_t kDumpSize = 0x140;

constexpr auto kGuestArrivalDelay = 500ms;  // Lo que tarda el fundido tras el teletransporte.  // Cuando el anfitrión elige, tarda unos 7 s.

// --- Pantallas del juego (objetos que siempre existen) ---------------------------
constexpr uintptr_t kPromptUiRva = 0x3C19D50;  // La ventana "Aceptar / Rechazar".
constexpr uintptr_t kLoadUiRva = 0x3C1F2D0;    // La pantalla de carga.
constexpr size_t kUiStateOffset = 0x74;
constexpr int32_t kUiOpening = 2;
constexpr int32_t kUiOpen = 3;
constexpr size_t kLoadTypeOffset = 0xC8;      // Qué la abrió: 3 = un desafío.
constexpr size_t kLoadRequestsOffset = 0xCC;  // byte: cuántos la tienen pedida.
constexpr int32_t kLoadTypeChallenge = 3;
constexpr size_t kCloseAnsweredSlot = 0x50 / 8;  // Cerrar la ventana y la pantalla que la contiene.
constexpr size_t kDeactivateSlot = 0x48 / 8;  // Función virtual Deactivate(pantalla, espera, forzar).

// La animación de salida de la ventana. Al terminar, la ventana se quita sola.
constexpr const char* kWindowOutro = "challengeWindow.Outro";

constexpr auto kPromptPatience = 1s;   // Tiempo para que la ventana se abra en esta PC.
constexpr auto kMissingPatience = 3s;  // Sin noticias del desafío: lo quitaron al cancelar.

using UpdateFn = void (*)(void* tracker, float seconds);
using AdvanceFn = void (*)(void* tracker);

// --- Avisos del invitado al anfitrión --------------------------------------------
// El juego ya manda por red "acepto" y "rechazo". Los usamos también en fases
// donde el juego no los usa, para avisar "ya llegué" (fase 4) y "me salgo"
// (fase 7). Así funciona igual por Steam que por red local.
using AnswerFn = void (*)(void* manager, void* player);  // jugador nulo = el de esta PC
constexpr uintptr_t kSendAcceptRva = 0x63B810;
constexpr uintptr_t kSendRejectRva = 0x63CA90;
using ReceivedFn = void (*)(void* tracker);
constexpr uintptr_t kAcceptedRva = 0x6358D0;  // (desafío): alguien aceptó
constexpr std::array<uint8_t, 9> kAcceptedExpected{
    0x40, 0x57,              // push rdi
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0x01,        // mov rax, [rcx]
};
constexpr uintptr_t kRejectedRva = 0x638D00;  // (desafío): alguien rechazó
constexpr std::array<uint8_t, 9> kRejectedExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0x01,        // mov rax, [rcx]
};

// Terminar un desafío (por ejemplo, perder la Defensa Nocturna porque destruyen
// la tina). El juego lo decide en la PC de quien lo eligió, pero la función no
// hace nada si esa PC no manda sobre el desafío. Así que el invitado se lo pide
// al anfitrión, que es quien manda.
constexpr uintptr_t kEndRva = 0x636AA0;  // (desafío, a, motivo)
constexpr std::array<uint8_t, 11> kEndExpected{
    0x44, 0x89, 0x44, 0x24, 0x18,  // mov [rsp+0x18], r8d
    0x89, 0x54, 0x24, 0x10,        // mov [rsp+0x10], edx
    0x55, 0x53,                    // push rbp; push rbx
};
using EndFn = void (*)(void* tracker, int32_t a, int32_t reason);

// Lo que llama un guion para hacer fallar un desafío (por ejemplo, cuando
// destruyen la tina). Solo lo vigilamos, para saber en qué PC ocurre.
constexpr uintptr_t kFailRva = 0x636FC0;  // (desafío, id del desafío)
constexpr std::array<uint8_t, 7> kFailExpected{
    0x48, 0x83, 0xEC, 0x28,  // sub rsp, 0x28
    0x3B, 0x51, 0x64,        // cmp edx, [rcx+0x64]
};
using FailFn = void (*)(void* tracker, uint32_t id);

// --- Un desafío para los que están juntos ----------------------------------------
// El juego guarda, por jugador, en qué desafío está. Con eso decide a quién le
// abre "Aceptar / Rechazar", a quién lleva al inicio y para quién cuentan los
// guiones. Al crear un desafío solo apunta al que lo eligió, aunque la función
// acepta una máscara con varios (un bit por jugador). Ponemos también a los que
// están cerca de él (ver challenge_players).
constexpr uintptr_t kCreateRva = 0x63DAB0;  // (tabla, máscara) -> desafío libre, ya asignado a esos jugadores
constexpr std::array<uint8_t, 10> kCreateExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x6C, 0x24, 0x10,  // mov [rsp+0x10], rbp
};
using CreateFn = void* (*)(void* table, uint64_t players);
constexpr uintptr_t kSetupRva = 0x636F10;  // (desafío, id, máscara, dueño, a, b): lo prepara y lo empieza a cargar
constexpr std::array<uint8_t, 10> kSetupExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x74, 0x24, 0x18,  // mov [rsp+0x18], rsi
};
using SetupFn = void (*)(void* tracker, uint32_t id, uint64_t players, int32_t owner, uint8_t a, uint8_t b);

// --- Solo uno decide --------------------------------------------------------------
// El que eligió el desafío acepta; los demás ven la misma ventana, pero ahí solo
// funciona "Rechazar".
constexpr uintptr_t kStartRva = 0x63D4D0;  // (gestor, id, jugador, a): alguien eligió un desafío
constexpr std::array<uint8_t, 12> kStartExpected{
    0x89, 0x54, 0x24, 0x10,              // mov [rsp+0x10], edx
    0x56, 0x57, 0x41, 0x56,              // push rsi; push rdi; push r14
    0x48, 0x83, 0xEC, 0x40,              // sub rsp, 0x40
};
using StartFn = void (*)(void* manager, uint32_t id, void* player, uint8_t a);
constexpr uintptr_t kLocalPlayerRva = 0x63C150;  // (gestor) -> jugador de esta PC
using LocalPlayerFn = void* (*)(void* manager);
// Mientras el anfitrión no contesta, el invitado repite la petición en cada
// fotograma. Cada una creaba otro desafío igual, y los repetidos se quedaban
// para siempre esperando respuesta y bloqueando a los jugadores.
constexpr auto kRepeatedStart = 3s;

// Salir de un desafío a medias: lo termina y regresa a los jugadores a la ciudad.
constexpr uintptr_t kManagerRva = 0x31C7C40;
constexpr uintptr_t kBackToCityRva = 0x63CEE0;  // (gestor, id del desafío, bandera)
using BackToCityFn = void (*)(void* manager, uint32_t id, bool flag);

// La ventana recibe aquí los botones: (ventana, evento, argumentos, cuántos).
constexpr uintptr_t kPromptInputRva = 0x4EDE50;
constexpr std::array<uint8_t, 6> kPromptInputExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
};
using PromptInputFn = void (*)(void* ui, uint32_t event, void* args, uint32_t count);
constexpr uintptr_t kPromptAnswerEventRva = 0x3C19D30;  // Evento "respondió" (primer argumento: sí o no).
constexpr size_t kArgTypeOffset = 0x18;
constexpr uint8_t kArgTypeMask = 0x8F;
constexpr uint8_t kArgTypeBool = 2;
constexpr size_t kArgValueOffset = 0x20;
constexpr auto kPromptLeftoverPatience = 500ms;
constexpr auto kPromptOutroPatience = 5s;  // Tiempo para que la ventana acabe de cargar y se pueda quitar.
constexpr uint64_t kGoneFrames = 60;       // Fotogramas sin noticias de un desafío: ya no existe.
using DeactivateFn = void (*)(void* ui, float delay, bool force);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
UpdateFn g_originalUpdate = nullptr;
ReceivedFn g_originalAccepted = nullptr;
ReceivedFn g_originalRejected = nullptr;
bool g_acceptedHooked = false;
bool g_rejectedHooked = false;
bool g_endHooked = false;
bool g_failHooked = false;
CreateFn g_originalCreate = nullptr;
SetupFn g_originalSetup = nullptr;
StartFn g_originalStart = nullptr;
PromptInputFn g_originalPromptInput = nullptr;
bool g_createHooked = false;
bool g_setupHooked = false;
bool g_startHooked = false;
bool g_promptInputHooked = false;
bool g_promptWasShared = false;  // Hubo una ventana de desafío con más jugadores.
Clock::time_point g_answeredAt{};  // Última vez que un desafío esperaba respuesta.
uint32_t g_remoteStart = 0;  // Último desafío que pidió otra PC, y cuándo.
Clock::time_point g_remoteStartTime{};
uint32_t g_pickedHere = 0;  // Último desafío que eligió el jugador de esta PC (hilo del juego).
FailFn g_originalFail = nullptr;
EndFn g_originalEnd = nullptr;
// Todo esto se usa solo en el hilo del juego.
// Cada desafío que está en marcha (los demás están en la fase 0 y no nos importan).
struct Watched {
  int32_t phase = -1;
  Clock::time_point since{};
  bool leftOut = false;  // Es de otros jugadores que están lejos.
  bool pushed = false;  // Ya lo pasamos a "Aceptar / Rechazar" nosotros.
  uint64_t lastFrame = 0;
};
std::map<void*, Watched> g_watched;  // El puntero solo sirve para reconocerlo.
Clock::time_point g_lastUpdate{};
uint64_t g_frame = 0;
bool g_holding = false;
int32_t g_loggedType = 0;
int g_loggedRequests = 0;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

void* LoadUi() { return reinterpret_cast<void*>(g_exeBase + kLoadUiRva); }

void* PromptUi() { return reinterpret_cast<void*>(g_exeBase + kPromptUiRva); }

bool PromptIsOpen() { return Field<int32_t>(PromptUi(), kUiStateOffset) == kUiOpen; }

bool PromptIsOpening() { return Field<int32_t>(PromptUi(), kUiStateOffset) == kUiOpening; }

bool ChallengeLoadScreenIsOpen() {
  return Field<int8_t>(LoadUi(), kLoadRequestsOffset) > 0 &&
         Field<int32_t>(LoadUi(), kLoadTypeOffset) == kLoadTypeChallenge;
}

void CloseLoadScreen() {
  void** functions = Field<void**>(LoadUi(), 0);
  reinterpret_cast<DeactivateFn>(functions[kDeactivateSlot])(LoadUi(), 0.0F, false);
}

// La ventana está dentro de otra pantalla, y hay que cerrar las dos. El juego lo
// hace con esta función virtual después de una respuesta.
void ClosePrompt() {
  void* ui = PromptUi();
  void** functions = Field<void**>(ui, 0);
  reinterpret_cast<void (*)(void*)>(functions[kCloseAnsweredSlot])(ui);
}

// Quita la ventana del desafío de la pantalla. ClosePrompt no basta: el dibujo
// solo se quita con su animación de salida, y esa la empiezan los botones.
// Devuelve false si la ventana todavía no terminó de cargar.
bool PlayPromptOutro() {
  return reinterpret_cast<game::scaleform::CallScreenFn>(g_exeBase + game::scaleform::kCallScreenRva)(PromptUi(), kWindowOutro, nullptr, 0, nullptr, 0.0F,
                                                                    0, nullptr);
}

void* Manager() { return reinterpret_cast<void*>(g_exeBase + kManagerRva); }

void SetSharedPhase(void* tracker, int32_t phase) {
  alignas(16) static uint8_t message[kNetMessageSize];
  const auto netObjectOf = reinterpret_cast<void* (*)(void*)>(g_exeBase + kNetObjectOfRva);
  const auto begin = reinterpret_cast<void (*)(void*, void*)>(g_exeBase + kNetWriteBeginRva);
  const auto write = reinterpret_cast<void (*)(void*, int, const void*, int)>(g_exeBase + kNetWriteFieldRva);
  const auto end = reinterpret_cast<void (*)(void*)>(g_exeBase + kNetWriteEndRva);
  begin(message, netObjectOf(static_cast<uint8_t*>(tracker) + kNetObjectIdOffset));
  write(message, 0, &phase, sizeof(phase));
  end(message);
}

// Para comparar un desafío elegido por el anfitrión con uno elegido por otro
// jugador: apuntamos sus primeros bytes en cada cambio de fase.
void DumpTracker(void* tracker) {
  const auto* bytes = static_cast<const uint8_t*>(tracker);
  for (size_t row = 0; row < kDumpSize; row += 32) {
    std::string line;
    for (size_t i = row; i < row + 32; ++i) {
      line += std::format("{:02X}", bytes[i]);
      if (i % 8 == 7) {
        line += ' ';
      }
    }
    log::Info("[Desafío]   +{:03X}: {}", row, line);
  }
}

// ¿Esta PC manda sobre el desafío? (función virtual del propio desafío)
bool IsInCharge(void* tracker) {
  void** functions = Field<void**>(tracker, 0);
  return reinterpret_cast<bool (*)(void*)>(functions[kInChargeSlot])(tracker);
}

void UpdateDetour(void* tracker, float seconds) {
  const bool leftOut = challenge_players::LeftOut(tracker);
  if (leftOut) {
    challenge_players::UpdateLeftOut(tracker, g_originalUpdate, seconds);
  } else {
    g_originalUpdate(tracker, seconds);
  }

  const int32_t phase = Field<int32_t>(tracker, kPhaseOffset);
  auto& holds = Field<int32_t>(tracker, kHoldsLoadScreenOffset);
  auto found = g_watched.find(tracker);
  if (found == g_watched.end()) {
    if (phase == 0 && holds <= 0) {
      return;
    }
    found = g_watched.emplace(tracker, Watched{}).first;
  }
  Watched& w = found->second;
  const auto now = Clock::now();
  g_lastUpdate = now;
  w.lastFrame = g_frame;
  w.leftOut = leftOut;
  g_holding = holds > 0;
  if (phase != w.phase) {
    log::Info("[Desafío] Desafío {:X}: fase {} -> {}{}", Field<uint32_t>(tracker, kChallengeIdOffset), w.phase, phase,
              leftOut ? " (de otro jugador que está lejos)" : "");
    w.phase = phase;
    w.since = now;
    w.pushed = false;
    DumpTracker(tracker);
  }

  // Invitado: la ventana "Aceptar / Rechazar" salió en otra PC.
  if (holds > 0 && phase == kPhasePrompt && !PromptIsOpen() && now - w.since > kPromptPatience &&
      game::session::IsGuest(g_exeBase)) {
    log::Info("[Desafío] Otro jugador decide si acepta el desafío; quito la pantalla de carga en esta PC");
    holds = 0;
    g_holding = false;
    CloseLoadScreen();
  }

  // Anfitrión: si lo eligió otro jugador, el aviso "ya llegó al punto de
  // inicio" solo ocurre en su PC y aquí el desafío se queda esperando. Lo
  // hacemos nosotros, igual que lo haría ese aviso.
  const uint32_t id = Field<uint32_t>(tracker, kChallengeIdOffset);
  if (phase == kPhaseTravel && !w.pushed && now - w.since > kTravelPatience && IsInCharge(tracker)) {
    w.pushed = true;
    log::Info("[Desafío] El desafío sigue esperando a que el jugador llegue; paso a \"Aceptar / Rechazar\"");
    reinterpret_cast<AdvanceFn>(g_exeBase + kAdvanceToPromptRva)(tracker);
  }
  // Invitado: en red el juego no avisa cuando llegamos al punto de inicio. El
  // teletransporte ya ocurrió al entrar en esta fase; esperamos a que termine el
  // fundido y se lo decimos al anfitrión.
  if (phase == kPhaseTravel && !w.pushed && now - w.since > kGuestArrivalDelay && !leftOut &&
      game::session::IsGuest(g_exeBase) && !IsInCharge(tracker)) {
    w.pushed = true;
    log::Info("[Desafío] Ya estoy en el punto de inicio del desafío {:X}; aviso al anfitrión", id);
    reinterpret_cast<AnswerFn>(g_exeBase + kSendAcceptRva)(Manager(), nullptr);
  }
  if (phase == kPhaseOver && !w.pushed && now - w.since > kOverPatience && IsInCharge(tracker)) {
    w.pushed = true;
    log::Info("[Desafío] El desafío terminó pero no pasa a los resultados; lo paso yo");
    SetSharedPhase(tracker, kPhaseResults);
  }
  if (phase == 0) {
    challenge_players::ReleaseCurtain(tracker);
  }
  if (phase == 0 && holds <= 0) {
    g_watched.erase(found);
  }
}

void* CreateDetour(void* table, uint64_t players) {
  const uint64_t together = challenge_players::WithNearby(players);
  log::Info("[Desafío] Nuevo desafío para los jugadores {:X} (lo eligió {:X})", together, players);
  return g_originalCreate(table, together);
}

// La llama la misma función que la anterior, justo después: nadie se movió entre las dos.
void SetupDetour(void* tracker, uint32_t id, uint64_t players, int32_t owner, uint8_t a, uint8_t b) {
  g_originalSetup(tracker, id, challenge_players::WithNearby(players), owner, a, b);
}

void StartDetour(void* manager, uint32_t id, void* player, uint8_t a) {
  const void* local = reinterpret_cast<LocalPlayerFn>(g_exeBase + kLocalPlayerRva)(manager);
  const bool pickedHere = player == nullptr || player == local;
  if (!pickedHere) {
    const auto now = Clock::now();
    const bool repeated = id == g_remoteStart && now - g_remoteStartTime < kRepeatedStart;
    g_remoteStart = id;
    g_remoteStartTime = now;
    if (repeated) {
      log::Info("[Desafío] Petición repetida del desafío {:X}; la ignoro", id);
      return;
    }
  }
  g_pickedHere = pickedHere ? id : 0;
  log::Info("[Desafío] Eligieron el desafío {:X} en {}", id, pickedHere ? "esta PC" : "otra PC");
  g_originalStart(manager, id, player, a);
}

// ¿El jugador de esta PC está en ese desafío, y el desafío sigue existiendo?
bool IsMine(const Watched& watched) { return !watched.leftOut && g_frame - watched.lastFrame < kGoneFrames; }

// El desafío que está esperando "Aceptar / Rechazar" (0 = ninguno).
uint32_t WaitingChallenge() {
  for (const auto& [tracker, watched] : g_watched) {
    if (watched.phase == kPhasePrompt && IsMine(watched)) {
      return Field<uint32_t>(tracker, kChallengeIdOffset);
    }
  }
  return 0;
}

void PromptInputDetour(void* ui, uint32_t event, void* args, uint32_t count) {
  const bool answered = ui == PromptUi() && count > 0 &&
                        event == *reinterpret_cast<uint32_t*>(g_exeBase + kPromptAnswerEventRva) &&
                        (Field<uint8_t>(args, kArgTypeOffset) & kArgTypeMask) == kArgTypeBool;
  if (answered && !game::session::PlayingAlone(g_exeBase)) {
    const bool accepted = Field<uint8_t>(args, kArgValueOffset) != 0;
    const uint32_t waiting = WaitingChallenge();
    // Al pulsar un botón, la ventana se quita sola del dibujo. Aunque la
    // respuesta no cuente, hay que cerrarla también en el juego.
    if (waiting == 0) {
      ClosePrompt();  // Ya se respondió en otra PC.
      return;
    }
    const bool canAccept = waiting == g_pickedHere;
    log::Info("[Desafío] Ventana del desafío: {} (decide {})", accepted ? "aceptar" : "rechazar",
              canAccept ? "esta PC" : "la otra PC");
    if (accepted && !canAccept) {
      ClosePrompt();  // Acepta quien lo eligió; esta PC solo se queda esperando.
      return;
    }
  }
  g_originalPromptInput(ui, event, args, count);
}

void FailDetour(void* tracker, uint32_t id) {
  log::Info("[Desafío] Un guion hace fallar el desafío {:X} (fase {}, mando: {})", id,
            Field<int32_t>(tracker, kPhaseOffset), IsInCharge(tracker) ? "sí" : "no");
  g_originalFail(tracker, id);
}

void EndDetour(void* tracker, int32_t a, int32_t reason) {
  log::Info("[Desafío] Terminar el desafío {:X}: a={}, motivo={} (fase {}, mando: {})",
            Field<uint32_t>(tracker, kChallengeIdOffset), a, reason, Field<int32_t>(tracker, kPhaseOffset),
            IsInCharge(tracker) ? "sí" : "no");
  const bool leaving = a == 0 && Field<int32_t>(tracker, kPhaseOffset) == kPhaseRunning;
  if (leaving && game::session::IsGuest(g_exeBase) && !IsInCharge(tracker)) {
    log::Info("[Desafío] Me salgo del desafío; aviso al anfitrión");
    reinterpret_cast<AnswerFn>(g_exeBase + kSendRejectRva)(Manager(), nullptr);
  }
  g_originalEnd(tracker, a, reason);
}

void AcceptedDetour(void* tracker) {
  if (Field<int32_t>(tracker, kPhaseOffset) == kPhaseTravel && IsInCharge(tracker)) {
    log::Info("[Desafío] El otro jugador ya llegó al punto de inicio; paso a \"Aceptar / Rechazar\"");
    reinterpret_cast<AdvanceFn>(g_exeBase + kAdvanceToPromptRva)(tracker);
    return;
  }
  g_originalAccepted(tracker);
}

void RejectedDetour(void* tracker) {
  if (Field<int32_t>(tracker, kPhaseOffset) == kPhaseRunning && IsInCharge(tracker) &&
      !game::session::PlayingAlone(g_exeBase)) {
    log::Info("[Desafío] El otro jugador se salió del desafío; regresan todos a la ciudad");
    // Lo mismo que hace el juego al salir desde la pausa, aunque esta PC no participe en él.
    const uint32_t id = Field<uint32_t>(tracker, kChallengeIdOffset);
    reinterpret_cast<EndFn>(g_exeBase + kEndRva)(tracker, 0, 0);
    reinterpret_cast<BackToCityFn>(g_exeBase + kBackToCityRva)(Manager(), id, true);
    return;
  }
  g_originalRejected(tracker);
}

// Quien no responde (o a quien le cancelan) se queda con la ventana puesta: si
// ya ningún desafío espera respuesta, la cerramos como lo hace el juego.
void CloseLeftoverPrompt() {
  const auto now = Clock::now();
  if (WaitingChallenge() != 0) {
    g_promptWasShared = !game::session::PlayingAlone(g_exeBase);
    g_answeredAt = now;
    return;
  }
  const auto waited = now - g_answeredAt;
  if (!g_promptWasShared || waited < kPromptLeftoverPatience) {
    return;
  }
  // Si cancelan mientras aún se está abriendo, hay que esperarla: después nadie la cerraría y
  // esta PC se quedaría sin controles.
  if (!PromptIsOpen() && !PromptIsOpening()) {
    g_promptWasShared = false;  // La cerró quien respondió.
    return;
  }
  const bool removed = PromptIsOpen() && PlayPromptOutro();
  if (removed || waited > kPromptOutroPatience) {
    g_promptWasShared = false;
    log::Info("[Desafío] El desafío ya no espera respuesta; cierro la ventana en esta PC (animación de salida: {})",
              removed ? "sí" : "no");
    ClosePrompt();
  }
}

void OnFrame() {
  ++g_frame;
  CloseLeftoverPrompt();
  const int32_t type = Field<int32_t>(LoadUi(), kLoadTypeOffset);
  const int requests = Field<int8_t>(LoadUi(), kLoadRequestsOffset);
  if (type != g_loggedType || requests != g_loggedRequests) {
    log::Info("[Carga] Pantalla de carga: tipo {}, pedida {} veces", type, requests);
    g_loggedType = type;
    g_loggedRequests = requests;
  }
  // Si el desafío desapareció con la pantalla puesta, ya nadie la va a quitar.
  if (g_holding && Clock::now() - g_lastUpdate > kMissingPatience) {
    g_holding = false;
    if (ChallengeLoadScreenIsOpen() && game::session::IsGuest(g_exeBase)) {
      log::Info("[Desafío] El desafío se canceló; quito la pantalla de carga que quedó puesta");
      CloseLoadScreen();
    }
  }
}

}  // namespace

bool PlayingHere() {
  return std::any_of(g_watched.begin(), g_watched.end(), [](const auto& entry) { return IsMine(entry.second); });
}

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Desafío", "actualizar el desafío", g_exeBase + kUpdateRva, kUpdateExpected,
                             &UpdateDetour, &g_originalUpdate);
  }
  if (!g_acceptedHooked) {
    g_acceptedHooked = hook::Install("Desafío", "alguien aceptó", g_exeBase + kAcceptedRva, kAcceptedExpected,
                                     &AcceptedDetour, &g_originalAccepted);
  }
  if (!g_rejectedHooked) {
    g_rejectedHooked = hook::Install("Desafío", "alguien rechazó", g_exeBase + kRejectedRva, kRejectedExpected,
                                     &RejectedDetour, &g_originalRejected);
  }
  if (!g_createHooked) {
    g_createHooked = hook::Install("Desafío", "crear el desafío", g_exeBase + kCreateRva, kCreateExpected,
                                   &CreateDetour, &g_originalCreate);
  }
  if (!g_setupHooked) {
    g_setupHooked = hook::Install("Desafío", "preparar el desafío", g_exeBase + kSetupRva, kSetupExpected,
                                  &SetupDetour, &g_originalSetup);
  }
  if (!g_startHooked) {
    g_startHooked = hook::Install("Desafío", "elegir un desafío", g_exeBase + kStartRva, kStartExpected, &StartDetour,
                                  &g_originalStart);
  }
  if (!g_promptInputHooked) {
    g_promptInputHooked = hook::Install("Desafío", "botones de la ventana del desafío", g_exeBase + kPromptInputRva,
                                        kPromptInputExpected, &PromptInputDetour, &g_originalPromptInput);
  }
  if (!g_failHooked) {
    g_failHooked = hook::Install("Desafío", "fallar el desafío desde un guion", g_exeBase + kFailRva, kFailExpected,
                                 &FailDetour, &g_originalFail);
  }
  if (!g_endHooked) {
    g_endHooked =
        hook::Install("Desafío", "terminar el desafío", g_exeBase + kEndRva, kEndExpected, &EndDetour, &g_originalEnd);
  }
}

}  // namespace so::challenge_loading
