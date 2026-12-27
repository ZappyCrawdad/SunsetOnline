#include "mod/challenge_loading.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <cstddef>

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
using DeactivateFn = void (*)(void* ui, float delay, bool force);

uintptr_t g_exeBase = 0;
bool g_hooked = false;
UpdateFn g_originalUpdate = nullptr;

// Todo esto se usa solo en el hilo del juego.
void* g_tracker = nullptr;  // Solo para reconocerlo: puede dejar de existir.
int32_t g_phase = -1;
Clock::time_point g_phaseSince{};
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

void UpdateDetour(void* tracker, float seconds) {
  g_originalUpdate(tracker, seconds);

  // La ciudad tiene muchos desafíos a la vez: solo nos importa el que pone la
  // pantalla de carga, y lo seguimos hasta que termine.
  auto& holds = Field<int32_t>(tracker, kHoldsLoadScreenOffset);
  if (holds > 0 && tracker != g_tracker) {
    g_tracker = tracker;
    g_phase = -1;
  }
  if (tracker != g_tracker) {
    return;
  }
  const auto now = Clock::now();
  g_lastUpdate = now;
  g_holding = holds > 0;
  const int32_t phase = Field<int32_t>(tracker, kPhaseOffset);
  if (phase != g_phase) {
    log::Info("[Desafío] Fase {} -> {}", g_phase, phase);
    g_phase = phase;
    g_phaseSince = now;
  }
  if (g_holding && phase == kPhasePrompt && !PromptIsOpen() && now - g_phaseSince > kPromptPatience &&
      game::session::IsGuest(g_exeBase)) {
    log::Info("[Desafío] Otro jugador decide si acepta el desafío; quito la pantalla de carga en esta PC");
    holds = 0;
    g_holding = false;
    CloseLoadScreen();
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

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Desafío", "actualizar el desafío", g_exeBase + kUpdateRva, kUpdateExpected,
                             &UpdateDetour, &g_originalUpdate);
  }
}

}  // namespace so::challenge_loading
