#include "mod/title_menu.hpp"

#include "core/byte_patch.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/scaleform.hpp"
#include "game/title_menu_patch.hpp"
#include "mod/chaos_session.hpp"
#include "mod/menu_files.hpp"

#include <array>
#include <chrono>
#include <optional>

namespace so::title_menu {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using game::scaleform::CommandHash;
using game::scaleform::Value;

// --- Comandos del menú principal ---------------------------------------------
constexpr uintptr_t kProcessCommandRva = 0x5159D0;
constexpr std::array<uint8_t, 15> kProcessCommandExpected{
    0x4C, 0x8B, 0xDC,                          // mov r11, rsp
    0x55,                                      // push rbp
    0x49, 0x8D, 0x6B, 0xA1,                    // lea rbp, [r11-0x5F]
    0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00,  // sub rsp, 0x90
};
constexpr uint32_t kStartCampaign = CommandHash("startCampaign");
constexpr uint32_t kLoadSave = CommandHash("titleLoadSave");
constexpr uint32_t kClose = CommandHash("close");

// --- El menú (hay uno solo y siempre está en el mismo lugar) --------------------
constexpr uintptr_t kMenuRva = 0x3C1BF00;
constexpr size_t kStateOffset = 0x74;
constexpr int32_t kStateOpen = 3;
constexpr size_t kSavesReadyOffset = 0xCB;           // El juego ya leyó las partidas guardadas.
constexpr uintptr_t kLatestSaveRva = 0x42ACB9C;      // La partida que abre "Continuar" (0 = ninguna).
constexpr auto kAutoStartDelay = 1500ms;             // Que termine la animación de entrada.
constexpr auto kAutoStartPatience = 20s;             // Después de esto, que elija el jugador.

// TitleMenu::Update(menú): el juego la llama en cada fotograma mientras el menú está abierto.
// (Los avisos de frame_events no sirven aquí: vienen de una pantalla de la partida.)
constexpr uintptr_t kUpdateSlotRva = 0x24B6DC8 + 0x18;
constexpr uintptr_t kUpdateRva = 0x515830;
using UpdateFn = void (*)(void* menu);

// --- La opción que agregamos --------------------------------------------------
// El menú muestra 6 opciones a la vez y el juego ya trae 5. Con una segunda
// opción nuestra, "Salir" quedaría escondida y habría que bajar para verla.
constexpr std::array kAddedOptions{
    game::title_menu_patch::Option{"LOC_ID_PLAY_CHAOS_SQUAD", "PLAY_CHAOS"},  // Este texto ya es del juego.
};
constexpr uint32_t kPlayChaos = CommandHash(kAddedOptions[0].command);
constexpr const char* kFile = "title";

uintptr_t g_exeBase = 0;
bool g_commandHooked = false;
bool g_registered = false;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;
bool g_updateHooked = false;
UpdateFn g_originalUpdate = nullptr;
std::optional<Clock::time_point> g_openSince;   // Desde cuándo esperamos en el menú...
std::optional<Clock::time_point> g_readySince;  // ...y desde cuándo se puede empezar.

template <class T>
T ReadGame(uintptr_t rva) {
  return *reinterpret_cast<const T*>(g_exeBase + rva);
}

// Lo mismo que hace el menú al elegir "Continuar": empezar y cerrarse.
void Continue(void* menu) {
  g_originalProcessCommand(menu, kStartCampaign, nullptr, 0);
  const Value self = Value::FromText(game::scaleform::ScreenName(menu));
  g_originalProcessCommand(menu, kClose, &self, 1);
}

void PlayChaosSquad(void* menu) {
  log::Info("[Menú] El jugador eligió jugar Pelotón Caos");
  chaos_session::Request();
  Continue(menu);
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  if (command == kPlayChaos) {
    chaos_session::TakeSwitch();  // El jugador se adelantó al cambio automático.
    PlayChaosSquad(menu);
    return;
  }
  if (command == kStartCampaign || command == kLoadSave) {
    chaos_session::TakeSwitch();
    chaos_session::CancelRequest();  // Eligió la campaña.
  }
  g_originalProcessCommand(menu, command, args, count);
}

bool MenuIsReady() {
  return ReadGame<int32_t>(kMenuRva + kStateOffset) == kStateOpen && ReadGame<uint8_t>(kMenuRva + kSavesReadyOffset) != 0 &&
         ReadGame<uint32_t>(kLatestSaveRva) != 0;
}

void ForgetWait() {
  g_openSince.reset();
  g_readySince.reset();
}

// Si el jugador pidió cambiar de modo desde la pausa, aquí seguimos por él.
void ContinueSwitch(void* menu) {
  if (!g_originalProcessCommand || !chaos_session::SwitchPending()) {
    ForgetWait();
    return;
  }
  const auto now = Clock::now();
  if (!g_openSince) {
    g_openSince = now;
    log::Info("[Menú] Menú principal abierto; preparo el cambio de modo");
  }
  if (now - *g_openSince > kAutoStartPatience) {
    log::Warn("[Menú] No pude empezar solo (estado {}, partidas leídas {}, última partida 0x{:X}); que elija el jugador",
              ReadGame<int32_t>(kMenuRva + kStateOffset), ReadGame<uint8_t>(kMenuRva + kSavesReadyOffset),
              ReadGame<uint32_t>(kLatestSaveRva));
    chaos_session::TakeSwitch();
    ForgetWait();
    return;
  }
  if (!MenuIsReady()) {
    g_readySince.reset();
    return;
  }
  if (!g_readySince) {
    g_readySince = now;
  }
  if (now - *g_readySince < kAutoStartDelay) {
    return;
  }
  ForgetWait();
  if (chaos_session::TakeSwitch() == chaos_session::Mode::ChaosSquad) {
    PlayChaosSquad(menu);
  } else {
    log::Info("[Menú] Vuelvo a la campaña");
    chaos_session::CancelRequest();
    Continue(menu);
  }
}

void UpdateDetour(void* menu) {
  g_originalUpdate(menu);
  ContinueSwitch(menu);
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool HookUpdate() {
  const uintptr_t original = g_exeBase + kUpdateRva;
  g_originalUpdate = reinterpret_cast<UpdateFn>(original);
  const auto result =
      hook::ReplaceFunctionPointer(g_exeBase + kUpdateSlotRva, original, reinterpret_cast<uintptr_t>(&UpdateDetour));
  if (result == hook::PatchResult::Failed) {
    log::Error("[Menú] No pude seguir al menú principal; el cambio de modo se termina a mano");
  } else if (result == hook::PatchResult::Applied) {
    log::Info("[Menú] Cambio de modo desde la pausa listo");
  }
  return result != hook::PatchResult::NotReady;
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  // Primero los comandos: la opción no debe aparecer si no la podemos atender.
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
  }
  if (!g_updateHooked) {
    g_updateHooked = HookUpdate();
  }
  if (g_originalProcessCommand && !g_registered && chaos_session::Enabled()) {
    g_registered = true;
    menu_files::Register({kFile, "opción \"Jugar Pelotón Caos\" agregada al menú principal", [](auto& menu) {
                            return game::title_menu_patch::AddOptions(menu, kAddedOptions);
                          }});
  }
}

bool Ready() { return menu_files::Applied(kFile); }

}  // namespace so::title_menu
