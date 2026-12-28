#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/scaleform.hpp"
#include "game/title_menu_patch.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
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
std::optional<Clock::time_point> g_readySince;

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

// Si el jugador pidió cambiar de modo desde la pausa, aquí seguimos por él.
void OnFrame() {
  if (!g_originalProcessCommand || !chaos_session::SwitchPending() || !MenuIsReady()) {
    g_readySince.reset();
    return;
  }
  const auto now = Clock::now();
  if (!g_readySince) {
    g_readySince = now;
  }
  if (now - *g_readySince < kAutoStartDelay) {
    return;
  }
  g_readySince.reset();
  void* menu = reinterpret_cast<void*>(g_exeBase + kMenuRva);
  if (chaos_session::TakeSwitch() == chaos_session::Mode::ChaosSquad) {
    PlayChaosSquad(menu);
  } else {
    log::Info("[Menú] Vuelvo a la campaña");
    chaos_session::CancelRequest();
    Continue(menu);
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  // Primero los comandos: la opción no debe aparecer si no la podemos atender.
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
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
