#include "mod/chaos_tab.hpp"

#include "core/byte_patch.hpp"
#include "core/log.hpp"
#include "game/pause_menu_patch.hpp"
#include "game/riot_menu_patch.hpp"
#include "game/scaleform.hpp"
#include "mod/chaos_background.hpp"
#include "mod/chaos_session.hpp"
#include "mod/menu_files.hpp"

#include <array>
#include <cstring>

namespace so::chaos_tab {
namespace {

using game::scaleform::CommandHash;
using game::scaleform::ProcessCommandFn;
using game::scaleform::Value;

// PauseChaosSquadUI::ProcessCommand(pantalla, comando, valores, cuántos). Cambiamos su
// lugar en la tabla de funciones de la pantalla: sus primeros bytes no se pueden
// mover a un trampolín, porque leen una dirección relativa.
constexpr uintptr_t kCommandSlotRva = 0x24B61B0 + 0x30;
constexpr uintptr_t kProcessCommandRva = 0x50F140;
constexpr uint32_t kPlaySelected = CommandHash("campaign_selected");

// "Salir al menú principal" es un comando de la pantalla de opciones de la pausa.
constexpr uintptr_t kOptionsScreenRva = 0x3C1A460;
constexpr uintptr_t kOptionsCommandRva = 0x4F4770;
constexpr uint32_t kOptionPressed = CommandHash("option_pressed");
constexpr int32_t kExitToMainMenu = 17;

uintptr_t g_exeBase = 0;
bool g_hooked = false;
bool g_commandsReady = false;
bool g_registered = false;
ProcessCommandFn g_originalProcessCommand = nullptr;

void ExitToMainMenu() {
  Value option;
  option.type = Value::kInt;
  option.integer = kExitToMainMenu;
  reinterpret_cast<ProcessCommandFn>(g_exeBase + kOptionsCommandRva)(reinterpret_cast<void*>(g_exeBase + kOptionsScreenRva),
                                                                     kOptionPressed, &option, 1);
}

void ProcessCommandDetour(void* screen, uint32_t command, const Value* args, uint32_t count) {
  if (command != kPlaySelected) {
    g_originalProcessCommand(screen, command, args, count);
    return;
  }
  const bool toCampaign = chaos_session::Active();
  log::Info("[Pestaña] El jugador pidió cambiar a {}; salgo al menú principal", toCampaign ? "la campaña" : "Pelotón Caos");
  chaos_session::RequestSwitch(toCampaign ? chaos_session::Mode::Campaign : chaos_session::Mode::ChaosSquad);
  ExitToMainMenu();
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool HookCommands() {
  const uintptr_t original = g_exeBase + kProcessCommandRva;
  const auto detour = reinterpret_cast<uintptr_t>(&ProcessCommandDetour);
  g_originalProcessCommand = reinterpret_cast<ProcessCommandFn>(original);
  std::array<uint8_t, sizeof(uintptr_t)> before;
  std::array<uint8_t, sizeof(uintptr_t)> after;
  std::memcpy(before.data(), &original, sizeof(original));
  std::memcpy(after.data(), &detour, sizeof(detour));
  switch (hook::PatchBytes(g_exeBase + kCommandSlotRva, before, after)) {
    case hook::PatchResult::NotReady:
      return false;
    case hook::PatchResult::Applied:
      g_commandsReady = true;
      log::Info("[Pestaña] Comandos de la pantalla de Pelotón Caos listos");
      return true;
    case hook::PatchResult::Failed:
      log::Error("[Pestaña] No pude atender los comandos de la pantalla de Pelotón Caos");
      return true;
  }
  return true;
}

bool PatchScreen(game::flash::Bytes& screen) {
  if (!game::pause_menu_patch::AdaptChaosSquadScreen(screen)) {
    return false;
  }
  if (chaos_background::Available() &&
      !game::pause_menu_patch::UseBackground(screen, chaos_background::kTexturePath)) {
    log::Warn("[Pestaña] No pude poner el fondo; queda el dibujo original");
  }
  return true;
}

}  // namespace

void Init(uintptr_t exeBase, const std::filesystem::path& modDirectory) {
  g_exeBase = exeBase;
  chaos_background::Init(exeBase, modDirectory);
}

void Tick() {
  chaos_background::Tick();
  if (!g_hooked) {
    g_hooked = HookCommands();
  }
  if (g_registered || !g_hooked) {
    return;
  }
  g_registered = true;
  // Esto les sirve también a los invitados, que tienen chaos_squad = 0.
  menu_files::Register({"riotobjectivecompletemenu", "Esc cierra la tabla de puntuación", &game::riot_menu_patch::CloseWithEscape});
  if (g_commandsReady && chaos_session::Enabled()) {
    menu_files::Register({"multiplayer", "pantalla de Pelotón Caos adaptada a PC", &PatchScreen});
    menu_files::Register({"pauseshell", "pestaña \"Pelotón Caos\" agregada a la pausa", &game::pause_menu_patch::AddChaosSquadTab});
  }
}

}  // namespace so::chaos_tab
