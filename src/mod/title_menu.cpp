#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/lobby.hpp"
#include "game/scaleform.hpp"
#include "game/title_menu_patch.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/chaos_session.hpp"
#include "mod/chaos_squad.hpp"
#include "mod/frame_events.hpp"
#include "mod/lan_host.hpp"
#include "mod/lan_role.hpp"
#include "mod/menu_files.hpp"
#include "mod/menu_texts.hpp"
#include "mod/mode_switch.hpp"
#include "mod/steam_lobby.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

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

// --- Las opciones que agregamos --------------------------------------------------
using game::title_menu_patch::Option;
constexpr Option kLobbyOption{"SUNSETONLINE_LOBBY", "OPEN_CHAOS_LOBBY"};
constexpr Option kRoleOption{"SUNSETONLINE_ROLE", "SWITCH_ROLE"};
constexpr uint32_t kOpenLobby = CommandHash(kLobbyOption.command);
constexpr uint32_t kSwitchRole = CommandHash(kRoleOption.command);
constexpr const char* kFile = "title";

uintptr_t g_exeBase = 0;
bool g_commandHooked = false;
bool g_registered = false;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;
LanRole g_shownRole = LanRole::Off;  // El que dice la lista ahora. Solo en el hilo del juego.
std::optional<Clock::time_point> g_waitingSince;  // Desde cuándo el menú espera al jugador.

std::string LobbyText(bool spanish) { return spanish ? "SALA DE PELOTÓN CAOS" : "CHAOS SQUAD LOBBY"; }

std::string RoleText(bool spanish) {
  if (lan_role::Current() == LanRole::Host) {
    return spanish ? "EN GRUPO: ANFITRIÓN" : "ONLINE: HOST";
  }
  return spanish ? "EN GRUPO: INVITADO" : "ONLINE: GUEST";
}

std::vector<Option> OptionsToAdd() {
  std::vector<Option> options;
  if (chaos_session::Enabled()) {
    options.push_back(kLobbyOption);
  }
  if (lan_role::CanSwitch()) {
    options.push_back(kRoleOption);
  }
  return options;
}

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

// Cuando cambia el papel, vuelve a armar la lista para que se lea el texto nuevo.
void RefreshList() {
  if (!WaitingForPlayer() || chaos_lobby::IsOpen() || g_shownRole == lan_role::Current()) {
    return;
  }
  const bool firstTime = g_shownRole == LanRole::Off;  // El menú ya se armó con este papel.
  g_shownRole = lan_role::Current();
  if (!firstTime) {
    const Value withoutIntro = Value::FromBool(false);
    reinterpret_cast<game::scaleform::CallScreenFn>(g_exeBase + game::scaleform::kCallScreenRva)(
        TitleMenu(), "UpdatePlayAsData", &withoutIntro, 1, nullptr, 0.0F, 0, nullptr);
  }
}

void PlayFromLobby() {
  if (!g_originalProcessCommand || !WaitingForPlayer()) {
    log::Warn("[Menú] El menú principal ya no está esperando; no empiezo Pelotón Caos");
    return;
  }
  log::Info("[Menú] Empiezo Pelotón Caos desde su sala");
  mode_switch::PrepareContinue();
  chaos_session::TakeSwitch();  // El jugador se adelantó al cambio automático.
  chaos_session::Request();
  Continue(TitleMenu());
}

// Al aceptar una invitación, el menú principal sigue al anfitrión: abre la sala de Pelotón Caos
// o, si él ya juega la campaña, entra a la nuestra (desde ahí el mod se une a la suya).
void FollowInvite() {
  if (!WaitingForPlayer()) {
    g_waitingSince.reset();
    return;
  }
  if (!g_waitingSince) {
    g_waitingSince = Clock::now();
  }
  const steam_lobby::HostStage host = steam_lobby::HostChaosStage();
  if (!steam_lobby::InviteWaiting() || host == steam_lobby::HostStage::None || chaos_lobby::IsOpen() ||
      chaos_session::SwitchPending() || Clock::now() - *g_waitingSince < kIntroTime) {
    return;
  }
  if (host == steam_lobby::HostStage::Campaign) {
    if (g_originalProcessCommand && mode_switch::PrepareContinue()) {
      steam_lobby::TakeInvite();
      log::Info("[Menú] El anfitrión juega la campaña; entro para unirme a él");
      chaos_session::CancelRequest();
      Continue(TitleMenu());
    }
    return;
  }
  if (!chaos_lobby::Ready()) {
    return;
  }
  steam_lobby::TakeInvite();
  log::Info("[Menú] Aceptaste una invitación; abro la sala de Pelotón Caos");
  chaos_lobby::Open(&PlayFromLobby, true);
}

bool IsPlayerChoice(uint32_t command) {
  return command == kOpenLobby || command == kSwitchRole || command == kStartCampaign ||
         command == kLoadSave;
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  if (chaos_lobby::IsOpen() && IsPlayerChoice(command)) {
    return;  // La sala está encima: esa tecla era para ella.
  }
  if (command == kOpenLobby) {
    steam_lobby::TakeInvite();
    chaos_lobby::Open(&PlayFromLobby);
    return;
  }
  if (command == kSwitchRole) {
    lan_role::Switch();
    RehostFromMenu();
    return;
  }
  if (command == kStartCampaign || command == kLoadSave) {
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
  menu_texts::Register(std::string(kLobbyOption.textKey), &LobbyText);
  menu_texts::Register(std::string(kRoleOption.textKey), &RoleText);
  frame_events::Subscribe(&RefreshList);
  frame_events::Subscribe(&FollowInvite);
  chaos_lobby::Init(exeBase);
}

void Tick() {
  chaos_lobby::Tick();
  // Primero los comandos: la opción no debe aparecer si no la podemos atender.
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
  }
  const bool lobbyReady = chaos_lobby::Ready() || !chaos_session::Enabled();
  if (g_originalProcessCommand && lobbyReady && !g_registered && !OptionsToAdd().empty()) {
    g_registered = true;
    menu_files::Register({kFile, "opciones agregadas al menú principal", [](auto& menu) {
                            return game::title_menu_patch::AddOptions(menu, OptionsToAdd());
                          }});
  }
}

bool Ready() { return menu_files::Applied(kFile); }

}  // namespace so::title_menu
