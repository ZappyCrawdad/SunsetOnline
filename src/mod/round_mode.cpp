#include "mod/round_mode.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "mod/chaos_session.hpp"

#include <array>
#include <cstddef>

namespace so::round_mode {
namespace {

using chaos_session::Mode;

// FindFirstMission(director, zona): la primera misión de la ronda. De ahí sale
// el punto de la ciudad donde aparecemos.
constexpr uintptr_t kFindFirstMissionRva = 0x55AA60;
constexpr std::array<uint8_t, 12> kFindFirstMissionExpected{
    0x40, 0x57,              // push rdi
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0xFA,        // mov rdi, rdx
    0x48, 0x85, 0xD2,        // test rdx, rdx
};
// FindNightDefense(director, zona): la defensa nocturna de esa zona.
constexpr uintptr_t kFindNightDefenseRva = 0x55AAC0;
using FindMissionFn = void* (*)(void* manager, void* area);

// Cambiar de paso: SetState(director+0x88, paso).
constexpr uintptr_t kSetStateRva = 0x11B1D50;
constexpr size_t kStateOffset = 0x88;
constexpr uint8_t kStateMissionRunning = 9;
constexpr uint8_t kStateStartNightDefense = 13;
using SetStateFn = void (*)(void* state, uint8_t value);

// El director solo manda en la PC anfitriona y cuando el juego está listo.
constexpr size_t kIsAuthoritySlot = 0x30 / sizeof(void*);
constexpr uintptr_t kIsReadyRva = 0x55DC40;

uintptr_t g_exeBase = 0;
bool g_hooked = false;
FindMissionFn g_originalFindFirstMission = nullptr;

void* FindFirstMissionDetour(void* manager, void* area) {
  if (chaos_session::Playing(Mode::NightDefense)) {
    if (void* mission = reinterpret_cast<FindMissionFn>(g_exeBase + kFindNightDefenseRva)(manager, area)) {
      return mission;
    }
    log::Warn("[Modo] Esta zona no tiene defensa nocturna");
  }
  return g_originalFindFirstMission(manager, area);
}

bool CanCommand(void* manager) {
  auto** functions = *static_cast<void***>(manager);
  return reinterpret_cast<bool (*)(void*)>(functions[kIsAuthoritySlot])(manager) &&
         reinterpret_cast<bool (*)()>(g_exeBase + kIsReadyRva)();
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Modo", "primera misión de la ronda", g_exeBase + kFindFirstMissionRva,
                             kFindFirstMissionExpected, &FindFirstMissionDetour, &g_originalFindFirstMission);
  }
}

bool TakeOver(void* manager) {
  const bool openWorld = chaos_session::Playing(Mode::OpenWorld);
  const bool nightDefense = chaos_session::Playing(Mode::NightDefense);
  if (!openWorld && !nightDefense) {
    return false;
  }
  if (!CanCommand(manager)) {
    return true;  // Lo intentamos en la próxima vuelta.
  }
  auto* state = static_cast<uint8_t*>(manager) + kStateOffset;
  reinterpret_cast<SetStateFn>(g_exeBase + kSetStateRva)(state, openWorld ? kStateMissionRunning : kStateStartNightDefense);
  log::Info("[Modo] {}", openWorld ? "Mundo abierto: la ciudad queda libre, sin misiones de Chaos Squad"
                                   : "Defensa Nocturna: empieza directamente");
  return true;
}

}  // namespace so::round_mode
