#include "mod/guest_exit.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/mode_switch.hpp"

#include <array>
#include <atomic>
#include <cstddef>

namespace so::guest_exit {
namespace {

// PauseOptionsUI::ProcessCommand(menú, orden, valores, cantidad).
constexpr uintptr_t kProcessCommandRva = 0x4F4770;
constexpr std::array<uint8_t, 8> kProcessCommandExpected{
    0x40, 0x53,              // push rbx
    0x55,                    // push rbp
    0x56,                    // push rsi
    0x48, 0x83, 0xEC, 0x40,  // sub rsp, 0x40
};
using ProcessCommandFn = void (*)(void* menu, uint32_t command, const void* values, uint32_t count);

constexpr uint32_t kOptionPressed = 0x91669F13;  // "option_pressed"
constexpr uint32_t kExitToMainMenu = 17;         // EXIT_TO_MAIN_MENU_ID en el menú de opciones.

// Un valor que llega de la interfaz (Scaleform): su tipo y su contenido.
constexpr size_t kValueTypeOffset = 0x18;
constexpr size_t kValueDataOffset = 0x20;
constexpr uint32_t kValueTypeMask = 0x8F;
constexpr uint32_t kValueTypeInt = 3;

// Lo que hace esa opción por dentro, si esta PC es la anfitriona.
constexpr uintptr_t kGetWorldStateRva = 0x125EB90;
constexpr uintptr_t kWorldReadyRva = 0x125F410;  // (mundo): ya se puede salir de él.
constexpr uintptr_t kEndWorldRva = 0x1260B80;    // (mundo): termina la partida.
constexpr uintptr_t kLeavingFlagRva = 0x42ACB30;
constexpr uintptr_t kBackToMenuFlagRva = 0x3C4653A;

uintptr_t g_exeBase = 0;
std::atomic<bool> g_menuRequested{false};
bool g_hooked = false;
ProcessCommandFn g_originalProcessCommand = nullptr;

uint32_t ReadUint(const void* object, size_t offset) {
  return *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(object) + offset);
}

bool WantsToExit(uint32_t command, const void* values, uint32_t count) {
  return command == kOptionPressed && count > 0 && values &&
         (ReadUint(values, kValueTypeOffset) & kValueTypeMask) == kValueTypeInt &&
         ReadUint(values, kValueDataOffset) == kExitToMainMenu;
}

void ProcessCommandDetour(void* menu, uint32_t command, const void* values, uint32_t count) {
  // Lo miramos antes: la función original puede cambiar los valores.
  const bool exit = WantsToExit(command, values, count);
  // Salir de Pelotón Caos regresa a la campaña, como en el original, seas anfitrión o invitado.
  // Si ya hay un cambio de modo pedido, esta salida es parte de él.
  const bool toCampaign = exit && !chaos_session::SwitchPending() &&
                          (chaos_session::Active() || game::session::IsChaosSquad(g_exeBase));
  g_originalProcessCommand(menu, command, values, count);
  if (!exit) {
    return;
  }
  if (game::session::IsGuest(g_exeBase)) {
    log::Info("[Salir] Dejo la partida del anfitrión");
    reinterpret_cast<void (*)()>(g_exeBase + game::net::kGameNetLeaveRva)();
  } else {
    log::Info("[Salir] El juego cierra su propia partida");
  }
  if (toCampaign) {
    mode_switch::Begin(chaos_session::Mode::Campaign, [] {});
  }
}

void OnFrame() {
  if (!g_menuRequested || !game::IsCurrentMode({g_exeBase}, game::GameMode::Gameplay)) {
    return;
  }
  void* world = reinterpret_cast<void* (*)()>(g_exeBase + kGetWorldStateRva)();
  if (!world || !reinterpret_cast<bool (*)(void*)>(g_exeBase + kWorldReadyRva)(world)) {
    return;  // Aún termina de entrar.
  }
  g_menuRequested = false;
  if (!game::session::IsHost(g_exeBase) || !game::session::PlayingAlone(g_exeBase)) {
    log::Info("[Salir] Ya no juegas solo; no salgo de la partida");
    return;
  }
  log::Info("[Salir] Salgo de tu partida al menú principal");
  *reinterpret_cast<uint8_t*>(g_exeBase + kLeavingFlagRva) = 1;
  reinterpret_cast<bool (*)(void*)>(g_exeBase + kEndWorldRva)(world);
  *reinterpret_cast<uint8_t*>(g_exeBase + kBackToMenuFlagRva) = 1;
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void RequestMainMenu() { g_menuRequested = true; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Salir", "opciones de la pausa", g_exeBase + kProcessCommandRva, kProcessCommandExpected,
                             &ProcessCommandDetour, &g_originalProcessCommand);
  }
}

}  // namespace so::guest_exit
