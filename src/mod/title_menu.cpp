#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/lobby.hpp"
#include "game/scaleform.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/chaos_session.hpp"
#include "mod/chaos_squad.hpp"
#include "mod/direct_join.hpp"
#include "mod/frame_events.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/lan_host.hpp"
#include "mod/lan_role.hpp"
#include "mod/mode_switch.hpp"
#include "mod/steam_lobby.hpp"

#include <array>
#include <chrono>
#include <optional>

namespace so::title_menu {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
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

// --- La pantalla del menú principal --------------------------------------------
constexpr uintptr_t kTitleMenuRva = 0x3C1BF00;
constexpr size_t kScreenStateOffset = 0x74;
constexpr int kScreenActive = 3;
constexpr auto kIntroTime = 3s;  // Lo que tarda en aparecer la lista.

uintptr_t g_exeBase = 0;
bool g_commandHooked = false;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;
bool g_joinedDirectly = false;
std::optional<Clock::time_point> g_waitingSince;  // Desde cuándo el menú espera al jugador.

// Lo mismo que hace el menú al elegir "Continuar": empezar y cerrarse.
void Continue(void* menu) {
  g_originalProcessCommand(menu, kStartCampaign, nullptr, 0);
  const Value self = Value::FromText(game::scaleform::ScreenName(menu));
  g_originalProcessCommand(menu, kClose, &self, 1);
}

void* TitleMenu() { return reinterpret_cast<void*>(g_exeBase + kTitleMenuRva); }

bool WaitingForPlayer() {
  return game::lobby::IsWaiting(reinterpret_cast<void*>(g_exeBase + game::lobby::kRva)) &&
         *reinterpret_cast<const int*>(static_cast<const uint8_t*>(TitleMenu()) + kScreenStateOffset) == kScreenActive;
}

// ¿Ya hay una partida del anfitrión a la que entrar?
bool HostIsPlaying() {
  const steam_lobby::HostStage host = steam_lobby::HostChaosStage();
  return host == steam_lobby::HostStage::Playing || host == steam_lobby::HostStage::Campaign;
}

void PlayFromLobby() {
  if (!g_originalProcessCommand || !WaitingForPlayer()) {
    log::Warn("[Menú] El menú principal ya no está esperando; no empiezo Pelotón Caos");
    return;
  }
  if (HostIsPlaying() && direct_join::Follow()) {
    return;
  }
  log::Info("[Menú] Empiezo Pelotón Caos desde su sala");
  mode_switch::PrepareContinue();
  chaos_session::TakeSwitch();  // El jugador se adelantó al cambio automático.
  chaos_session::Request();
  Continue(TitleMenu());
}

// Entra a nuestra campaña para que, desde ahí, el mod se una a la partida del anfitrión.
bool EnterCampaignToJoin(const char* why) {
  if (!g_originalProcessCommand || !mode_switch::PrepareContinue()) {
    return false;  // Aún guarda la partida que acabamos de dejar: lo repetimos.
  }
  log::Info("[Menú] {}", why);
  chaos_session::CancelRequest();
  Continue(TitleMenu());
  return true;
}

// Ctrl + F9 desde una partida propia: aquí, sin ninguna partida que cortar, pasamos a invitado.
void FollowLanJoin() {
  RequestJoin();
  if (lan_role::Current() == LanRole::Host) {
    lan_role::Switch();
    RehostFromMenu();
    g_waitingSince = Clock::now();  // Que termine de rehacerse la partida del menú.
    return;
  }
  if (EnterCampaignToJoin("Entro a la campaña para buscar la partida de tu red")) {
    TakeLanJoin();
  }
}

// Al aceptar una invitación, el menú principal sigue al anfitrión: abre la sala de Pelotón Caos
// o, si él ya juega la campaña, entra a la nuestra.
void FollowInvite() {
  const steam_lobby::HostStage host = steam_lobby::HostChaosStage();
  if (!steam_lobby::InviteWaiting() || host == steam_lobby::HostStage::None) {
    return;
  }
  if (host == steam_lobby::HostStage::Campaign) {
    if (EnterCampaignToJoin("El anfitrión juega la campaña; entro para unirme a él")) {
      steam_lobby::TakeInvite();
    }
  } else if (chaos_lobby::Ready()) {
    steam_lobby::TakeInvite();
    log::Info("[Menú] Aceptaste una invitación; abro la sala de Pelotón Caos");
    chaos_lobby::Open(&PlayFromLobby, true);
  }
}

// El menú se cierra solo al elegir una opción. Si entramos sin elegir ninguna, lo cerramos nosotros.
void CloseIfLeftOpen() {
  const int state = *reinterpret_cast<const int*>(static_cast<const uint8_t*>(TitleMenu()) + kScreenStateOffset);
  if (!g_joinedDirectly || !g_originalProcessCommand || !game::IsCurrentMode({g_exeBase}, game::GameMode::Loading)) {
    return;
  }
  g_joinedDirectly = false;
  if (state == kScreenActive) {
    log::Info("[Menú] Empieza la partida del anfitrión; cierro el menú principal");
    const Value self = Value::FromText(game::scaleform::ScreenName(TitleMenu()));
    g_originalProcessCommand(TitleMenu(), kClose, &self, 1);
  }
}

void OnFrame() {
  if (direct_join::Active() && game::IsCurrentMode({g_exeBase}, game::GameMode::Lobby)) {
    g_joinedDirectly = true;
  }
  CloseIfLeftOpen();
  if (direct_join::Active()) {
    return;
  }
  if (!WaitingForPlayer()) {
    g_waitingSince.reset();
    return;
  }
  if (!g_waitingSince) {
    g_waitingSince = Clock::now();
  }
  if (chaos_lobby::IsOpen() || chaos_session::SwitchPending()) {
    return;
  }
  if (steam_lobby::InviteWaiting() && HostIsPlaying() && direct_join::Follow()) {
    return;
  }
  if (Clock::now() - *g_waitingSince < kIntroTime) {
    return;
  }
  if (LanJoinWaiting()) {
    FollowLanJoin();
  } else {
    FollowInvite();
  }
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  const bool starts = command == kStartCampaign || command == kLoadSave;
  if (starts && (chaos_lobby::IsOpen() || direct_join::Active())) {
    return;  // La sala está encima y esa tecla era para ella, o ya vamos con el anfitrión.
  }
  if (starts) {
    chaos_session::TakeSwitch();
    chaos_session::CancelRequest();  // Eligió la campaña.
    steam_lobby::TakeInvite();
  }
  if (command == kStartCampaign) {
    mode_switch::PrepareContinue();
  }
  g_originalProcessCommand(menu, command, args, count);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
  chaos_lobby::Init(exeBase);
}

void Tick() {
  chaos_lobby::Tick();
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
  }
}

}  // namespace so::title_menu
