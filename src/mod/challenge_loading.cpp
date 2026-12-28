#include "mod/challenge_loading.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/steam_tunnel.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <map>
#include <optional>
#include <mutex>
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

// Quién juega el desafío: una máscara con un bit por jugador (bit 0 = el
// anfitrión). El juego solo cuenta lo que pasa (por ejemplo, que destruyan la
// tina en la Defensa Nocturna) para los jugadores de esa máscara, y solo pone
// al que lo eligió. Si lo elige el invitado, el anfitrión (que es quien manda)
// queda fuera y nunca se entera de que perdieron.
constexpr size_t kParticipantsOffset = 0x58;
constexpr uintptr_t kSetParticipantsRva = 0x63A170;  // (desafío, máscara): la manda por red (campo 3).
constexpr auto kGuestArrivalDelay = 500ms;  // Lo que tarda el fundido tras el teletransporte.  // Cuando el anfitrión elige, tarda unos 7 s.

// --- Pantallas del juego (objetos que siempre existen) ---------------------------
constexpr uintptr_t kPromptUiRva = 0x3C19D50;  // La ventana "Aceptar / Rechazar".
constexpr uintptr_t kLoadUiRva = 0x3C1F2D0;    // La pantalla de carga.
constexpr size_t kUiStateOffset = 0x74;
constexpr int32_t kUiOpen = 3;
constexpr size_t kLoadTypeOffset = 0xC8;      // Qué la abrió: 3 = un desafío.
constexpr size_t kLoadRequestsOffset = 0xCC;  // byte: cuántos la tienen pedida.
constexpr int32_t kLoadTypeChallenge = 3;
constexpr size_t kDeactivateSlot = 0x48 / 8;  // Función virtual Deactivate(pantalla, espera, forzar).

constexpr auto kPromptPatience = 1s;   // Tiempo para que la ventana se abra en esta PC.
constexpr auto kMissingPatience = 3s;  // Sin noticias del desafío: lo quitaron al cancelar.

using UpdateFn = void (*)(void* tracker, float seconds);
using AdvanceFn = void (*)(void* tracker);

// Mismos bytes que esperamos al inicio de AdvanceToPrompt.
constexpr std::array<uint8_t, 11> kAdvanceExpected{
    0x48, 0x81, 0xEC, 0x48, 0x02, 0x00, 0x00,  // sub rsp, 0x248
    0x80, 0x79, 0x49, 0x00,                    // cmp byte [rcx+0x49], 0
};
constexpr uint8_t kArrivedTopic = 1;  // Mensaje del mod: "llegué al punto de inicio del desafío".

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

// Los guiones (por ejemplo "fallar el desafío" cuando destruyen la tina) buscan
// el desafío del jugador LOCAL. En el anfitrión eso es el jugador 0, y si el
// desafío lo eligió otro jugador, el jugador 0 no tiene ninguno y el guion no
// hace nada. Si no hay, buscamos el desafío en marcha de otro jugador.
constexpr uintptr_t kLocalChallengeRva = 0x63C390;  // (gestor) -> desafío del jugador local
constexpr std::array<uint8_t, 9> kLocalChallengeExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0xD9,        // mov rbx, rcx
};
using LocalChallengeFn = void* (*)(void* manager);
constexpr uintptr_t kPlayerChallengeRva = 0x63DDF0;  // (gestor + 0x10, jugador) -> desafío de ese jugador
using PlayerChallengeFn = void* (*)(void* table, int32_t player);
constexpr int32_t kMaxPlayers = 8;
constexpr uint8_t kEndTopic = 2;  // Mensaje del mod: "el desafío terminó así".
struct EndRequest {
  uint32_t id = 0;
  int32_t a = 0;
  int32_t reason = 0;
};
using DeactivateFn = void (*)(void* ui, float delay, bool force);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
UpdateFn g_originalUpdate = nullptr;
bool g_advanceHooked = false;
AdvanceFn g_originalAdvance = nullptr;
std::atomic<uint32_t> g_arrived{0};  // Desafío al que otro jugador ya llegó (0 = ninguno).
bool g_endHooked = false;
bool g_failHooked = false;
bool g_localHooked = false;
LocalChallengeFn g_originalLocal = nullptr;
FailFn g_originalFail = nullptr;
EndFn g_originalEnd = nullptr;
std::mutex g_endMutex;
std::optional<EndRequest> g_endRequest;  // Lo que pidió el invitado (se usa en el hilo del juego).

// Todo esto se usa solo en el hilo del juego.
// Cada desafío que está en marcha (los demás están en la fase 0 y no nos importan).
struct Watched {
  int32_t phase = -1;
  Clock::time_point since{};
  bool pushed = false;  // Ya lo pasamos a "Aceptar / Rechazar" nosotros.
  bool everyoneIn = false;  // Ya agregamos a todos los jugadores al desafío.
};
std::map<void*, Watched> g_watched;  // El puntero solo sirve para reconocerlo.
Clock::time_point g_lastUpdate{};
bool g_holding = false;
int32_t g_loggedType = 0;
int g_loggedRequests = 0;

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

void* LoadUi() { return reinterpret_cast<void*>(g_exeBase + kLoadUiRva); }

bool PromptIsOpen() {
  return Field<int32_t>(reinterpret_cast<void*>(g_exeBase + kPromptUiRva), kUiStateOffset) == kUiOpen;
}

bool ChallengeLoadScreenIsOpen() {
  return Field<int8_t>(LoadUi(), kLoadRequestsOffset) > 0 &&
         Field<int32_t>(LoadUi(), kLoadTypeOffset) == kLoadTypeChallenge;
}

void CloseLoadScreen() {
  void** functions = Field<void**>(LoadUi(), 0);
  reinterpret_cast<DeactivateFn>(functions[kDeactivateSlot])(LoadUi(), 0.0F, false);
}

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
  g_originalUpdate(tracker, seconds);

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
  g_holding = holds > 0;
  if (phase != w.phase) {
    log::Info("[Desafío] Desafío {:X}: fase {} -> {}", Field<uint32_t>(tracker, kChallengeIdOffset), w.phase, phase);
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
  const bool otherArrived = g_arrived.load() == id;
  if (phase == kPhaseTravel && !w.pushed && (otherArrived || now - w.since > kTravelPatience) && IsInCharge(tracker)) {
    w.pushed = true;
    if (otherArrived) {
      log::Info("[Desafío] El otro jugador ya llegó al punto de inicio; paso a \"Aceptar / Rechazar\"");
    } else {
      log::Info("[Desafío] El desafío sigue esperando a que el jugador llegue; paso a \"Aceptar / Rechazar\"");
    }
    reinterpret_cast<AdvanceFn>(g_exeBase + kAdvanceToPromptRva)(tracker);
  }
  // Invitado: en red el juego no avisa cuando llegamos al punto de inicio. El
  // teletransporte ya ocurrió al entrar en esta fase; esperamos a que termine el
  // fundido y se lo decimos al anfitrión.
  if (phase == kPhaseTravel && !w.pushed && now - w.since > kGuestArrivalDelay && game::session::IsGuest(g_exeBase) &&
      !IsInCharge(tracker)) {
    w.pushed = true;
    log::Info("[Desafío] Ya estoy en el punto de inicio del desafío {:X}; aviso al anfitrión", id);
    steam_tunnel::SendToAll(kArrivedTopic, &id, sizeof(id));
  }
  // Anfitrión: que todos los jugadores de la partida cuenten en el desafío.
  if ((phase == kPhasePrompt || phase == kPhaseRunning) && !w.everyoneIn && IsInCharge(tracker)) {
    w.everyoneIn = true;
    const uint32_t players = game::session::PlayerCount(g_exeBase);
    const uint64_t current = Field<uint64_t>(tracker, kParticipantsOffset);
    const uint64_t everyone = players >= 64 ? ~0ull : (1ull << players) - 1;
    if (players > 1 && (current | everyone) != current) {
      log::Info("[Desafío] Solo juega(n) {:X}; agrego a todos los jugadores ({:X})", current, current | everyone);
      reinterpret_cast<void (*)(void*, uint64_t)>(g_exeBase + kSetParticipantsRva)(tracker, current | everyone);
    }
  }
  // Anfitrión: el invitado nos pidió terminar este desafío.
  if (phase == kPhaseRunning && IsInCharge(tracker)) {
    std::optional<EndRequest> request;
    {
      std::lock_guard lock(g_endMutex);
      if (g_endRequest && g_endRequest->id == id) {
        request.swap(g_endRequest);
      }
    }
    if (request) {
      log::Info("[Desafío] El otro jugador terminó el desafío {:X} (motivo {}); lo termino aquí también", id,
                request->reason);
      g_originalEnd(tracker, request->a, request->reason);
    }
  }
  if (phase == kPhaseOver && !w.pushed && now - w.since > kOverPatience && IsInCharge(tracker)) {
    w.pushed = true;
    log::Info("[Desafío] El desafío terminó pero no pasa a los resultados; lo paso yo");
    SetSharedPhase(tracker, kPhaseResults);
  }
  if (phase != kPhaseTravel && otherArrived) {
    g_arrived = 0;
  }

  if (phase == 0 && holds <= 0) {
    g_watched.erase(found);
  }
}

// El juego llama a esto cuando el jugador llegó al punto de inicio. En el
// invitado no sirve (no manda sobre el desafío), así que se lo contamos al anfitrión.
void AdvanceDetour(void* tracker) {
  if (game::session::IsGuest(g_exeBase) && !IsInCharge(tracker)) {
    const uint32_t id = Field<uint32_t>(tracker, kChallengeIdOffset);
    log::Info("[Desafío] Llegué al punto de inicio del desafío {:X}; aviso al anfitrión", id);
    steam_tunnel::SendToAll(kArrivedTopic, &id, sizeof(id));
  }
  g_originalAdvance(tracker);
}

void* LocalChallengeDetour(void* manager) {
  void* mine = g_originalLocal(manager);
  if (mine != nullptr || !game::session::IsHost(g_exeBase) || game::session::PlayingAlone(g_exeBase)) {
    return mine;
  }
  const auto ofPlayer = reinterpret_cast<PlayerChallengeFn>(g_exeBase + kPlayerChallengeRva);
  for (int32_t player = 0; player < kMaxPlayers; ++player) {
    void* other = ofPlayer(static_cast<uint8_t*>(manager) + 0x10, player);
    if (other != nullptr && Field<int32_t>(other, kPhaseOffset) == kPhaseRunning) {
      return other;  // El desafío en marcha del otro jugador.
    }
  }
  return nullptr;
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
  if (game::session::IsGuest(g_exeBase) && Field<int32_t>(tracker, kPhaseOffset) == kPhaseRunning &&
      !IsInCharge(tracker)) {
    const EndRequest request{Field<uint32_t>(tracker, kChallengeIdOffset), a, reason};
    log::Info("[Desafío] El desafío {:X} terminó aquí (motivo {}); se lo pido al anfitrión", request.id, reason);
    steam_tunnel::SendToAll(kEndTopic, &request, sizeof(request));
  }
  g_originalEnd(tracker, a, reason);
}

void OnEnd(uint64_t, const uint8_t* data, size_t size) {
  if (size == sizeof(EndRequest)) {
    EndRequest request;
    std::memcpy(&request, data, sizeof(request));
    std::lock_guard lock(g_endMutex);
    g_endRequest = request;
  }
}

void OnArrived(uint64_t, const uint8_t* data, size_t size) {
  if (size == sizeof(uint32_t)) {
    uint32_t id = 0;
    std::memcpy(&id, data, sizeof(id));
    g_arrived = id;
  }
}

void OnFrame() {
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

bool AnyActive() { return !g_watched.empty(); }

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
  steam_tunnel::OnMessage(kArrivedTopic, &OnArrived);
  steam_tunnel::OnMessage(kEndTopic, &OnEnd);
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Desafío", "actualizar el desafío", g_exeBase + kUpdateRva, kUpdateExpected,
                             &UpdateDetour, &g_originalUpdate);
  }
  if (!g_advanceHooked) {
    g_advanceHooked = hook::Install("Desafío", "llegar al inicio del desafío", g_exeBase + kAdvanceToPromptRva,
                                    kAdvanceExpected, &AdvanceDetour, &g_originalAdvance);
  }
  if (!g_localHooked) {
    g_localHooked = hook::Install("Desafío", "buscar el desafío del jugador", g_exeBase + kLocalChallengeRva,
                                  kLocalChallengeExpected, &LocalChallengeDetour, &g_originalLocal);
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
