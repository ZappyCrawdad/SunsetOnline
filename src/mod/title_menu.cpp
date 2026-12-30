#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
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

#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace so::title_menu {
namespace {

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

// --- La opción que agregamos --------------------------------------------------
using game::title_menu_patch::Option;
constexpr Option kPlayChaosOption{"LOC_ID_PLAY_CHAOS_SQUAD", "PLAY_CHAOS"};  // Este texto ya es del juego.
constexpr Option kLobbyOption{"SUNSETONLINE_LOBBY", "OPEN_CHAOS_LOBBY"};
constexpr Option kRoleOption{"SUNSETONLINE_ROLE", "SWITCH_ROLE"};
constexpr uint32_t kPlayChaos = CommandHash(kPlayChaosOption.command);
constexpr uint32_t kOpenLobby = CommandHash(kLobbyOption.command);
constexpr uint32_t kSwitchRole = CommandHash(kRoleOption.command);
constexpr const char* kFile = "title";

uintptr_t g_exeBase = 0;
bool g_commandHooked = false;
bool g_registered = false;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;
void* g_menuToRefresh = nullptr;  // Solo en el hilo del juego.
void* g_menuUnderLobby = nullptr;  // El menú desde el que se abrió la sala.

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
    options.push_back(kPlayChaosOption);
    if (chaos_lobby::Ready()) {
      options.push_back(kLobbyOption);
    }
  }
  if (lan_role::CanSwitch()) {
    options.push_back(kRoleOption);
  }
  return options;
}

// Vuelve a armar la lista para que se lean los textos nuevos. Esperamos al siguiente
// fotograma porque el menú todavía está atendiendo la tecla que nos llamó.
void RefreshList() {
  if (void* menu = std::exchange(g_menuToRefresh, nullptr)) {
    const Value withoutIntro = Value::FromBool(false);
    reinterpret_cast<game::scaleform::CallScreenFn>(g_exeBase + game::scaleform::kCallScreenRva)(
        menu, "UpdatePlayAsData", &withoutIntro, 1, nullptr, 0.0F, 0, nullptr);
  }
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

void PlayFromLobby() {
  if (void* menu = std::exchange(g_menuUnderLobby, nullptr)) {
    PlayChaosSquad(menu);
  }
}

bool IsPlayerChoice(uint32_t command) {
  return command == kPlayChaos || command == kOpenLobby || command == kSwitchRole || command == kStartCampaign ||
         command == kLoadSave;
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  if (chaos_lobby::IsOpen() && IsPlayerChoice(command)) {
    return;  // La sala está encima: esa tecla era para ella.
  }
  if (command == kPlayChaos) {
    chaos_session::TakeSwitch();  // El jugador se adelantó al cambio automático.
    PlayChaosSquad(menu);
    return;
  }
  if (command == kOpenLobby) {
    g_menuUnderLobby = menu;
    chaos_lobby::Open();
    return;
  }
  if (command == kSwitchRole) {
    lan_role::Switch();
    RehostFromMenu();
    g_menuToRefresh = menu;
    return;
  }
  if (command == kStartCampaign || command == kLoadSave) {
    chaos_session::TakeSwitch();
    chaos_session::CancelRequest();  // Eligió la campaña.
  }
  g_originalProcessCommand(menu, command, args, count);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  menu_texts::Register(std::string(kLobbyOption.textKey), &LobbyText);
  menu_texts::Register(std::string(kRoleOption.textKey), &RoleText);
  frame_events::Subscribe(&RefreshList);
  chaos_lobby::Init(exeBase, &PlayFromLobby);
}

void Tick() {
  chaos_lobby::Tick();
  // Primero los comandos: la opción no debe aparecer si no la podemos atender.
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
  }
  if (g_originalProcessCommand && !g_registered && !OptionsToAdd().empty()) {
    g_registered = true;
    menu_files::Register({kFile, "opciones agregadas al menú principal", [](auto& menu) {
                            return game::title_menu_patch::AddOptions(menu, OptionsToAdd());
                          }});
  }
}

bool Ready() { return menu_files::Applied(kFile); }

}  // namespace so::title_menu
