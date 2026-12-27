#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/scaleform.hpp"
#include "game/title_menu_patch.hpp"
#include "game/ui_file.hpp"
#include "mod/chaos_session.hpp"
#include "mod/menu_texts.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <string>
#include <vector>

namespace so::title_menu {
namespace {

using game::scaleform::CommandHash;
using game::scaleform::Value;

// --- Abrir archivos de la interfaz -------------------------------------------
// IGFileOpener::OpenFile(abridor, ruta, opciones, modo) -> archivo.
constexpr uintptr_t kOpenFileRva = 0x194BA50;
constexpr std::array<uint8_t, 9> kOpenFileExpected{
    0x40, 0x53,                                // push rbx
    0x48, 0x81, 0xEC, 0x50, 0x02, 0x00, 0x00,  // sub rsp, 0x250
};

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

// --- Las opciones que agregamos ----------------------------------------------
struct ModeOption {
  chaos_session::Mode mode;
  game::title_menu_patch::Option option;
};
constexpr std::array kModeOptions{
    ModeOption{chaos_session::Mode::ChaosSquad, {"LOC_ID_PLAY_CHAOS_SQUAD", "PLAY_CHAOS"}},  // Este texto ya es del juego.
    ModeOption{chaos_session::Mode::OpenWorld, {menu_texts::kOpenWorldKey, "PLAY_OPEN_WORLD"}},
    ModeOption{chaos_session::Mode::NightDefense, {menu_texts::kNightDefenseKey, "PLAY_NIGHT_DEFENSE"}},
};

uintptr_t g_exeBase = 0;
bool g_openHooked = false;
bool g_commandHooked = false;
std::atomic<bool> g_patched{false};

using OpenFileFn = void* (*)(void* opener, const char* path, int flags, int mode);
OpenFileFn g_originalOpenFile = nullptr;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;

// El menú ya modificado. Se prepara una vez y no se vuelve a tocar, porque el
// juego puede seguir leyéndolo.
std::vector<uint8_t> g_menu;

bool IsTitleMenu(const char* path) {
  std::string name(path);
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::ranges::replace(name, '/', '\\');
  return name.ends_with("\\title.gfx") || name.ends_with("\\title.swf");
}

// Prepara g_menu a partir del archivo que abrió el juego.
bool PrepareMenu(void* file) {
  auto bytes = game::ui_file::ReadAll(file);
  if (!bytes) {
    log::Warn("[Menú] No pude leer el menú principal; no agrego las opciones");
    return false;
  }
  std::vector<game::title_menu_patch::Option> options;
  for (const ModeOption& entry : kModeOptions) {
    options.push_back(entry.option);
  }
  if (!game::title_menu_patch::AddOptions(*bytes, options)) {
    log::Warn("[Menú] El menú principal no es el que esperaba ({} bytes); no agrego las opciones", bytes->size());
    return false;
  }
  g_menu = std::move(*bytes);
  return true;
}

// Devuelve el archivo que debe usar el juego: el nuestro, o el suyo si algo falla.
void* WithModeOptions(void* opener, const char* path, int flags, int mode, void* file) {
  if (g_menu.empty() && !PrepareMenu(file)) {
    // Quizá leímos una parte: el juego necesita el archivo desde el principio.
    game::ui_file::Release(g_exeBase, file);
    return g_originalOpenFile(opener, path, flags, mode);
  }
  void* ours = game::ui_file::CreateFromMemory(g_exeBase, g_menu);
  if (!ours) {
    log::Warn("[Menú] Sin memoria para el menú modificado; no agrego las opciones");
    game::ui_file::Release(g_exeBase, file);
    return g_originalOpenFile(opener, path, flags, mode);
  }
  game::ui_file::Release(g_exeBase, file);
  g_patched = true;
  log::Info("[Menú] Opciones de multijugador agregadas al menú principal ({} bytes)", g_menu.size());
  return ours;
}

void* OpenFileDetour(void* opener, const char* path, int flags, int mode) {
  void* file = g_originalOpenFile(opener, path, flags, mode);
  if (file && path && chaos_session::Enabled() && IsTitleMenu(path)) {
    return WithModeOptions(opener, path, flags, mode, file);
  }
  return file;
}

// Lo mismo que hace el menú al elegir "Continuar": empezar y cerrarse.
void Play(void* menu, chaos_session::Mode mode) {
  log::Info("[Menú] El jugador eligió: {}", chaos_session::ModeName(mode));
  chaos_session::Request(mode);
  g_originalProcessCommand(menu, kStartCampaign, nullptr, 0);
  const Value self = Value::FromText(game::scaleform::ScreenName(menu));
  g_originalProcessCommand(menu, kClose, &self, 1);
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  for (const ModeOption& entry : kModeOptions) {
    if (command == CommandHash(entry.option.command)) {
      Play(menu, entry.mode);
      return;
    }
  }
  if (command == kStartCampaign || command == kLoadSave) {
    chaos_session::CancelRequest();  // Eligió la campaña.
  }
  g_originalProcessCommand(menu, command, args, count);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  // Primero los comandos: la opción no debe aparecer si no la podemos atender.
  if (!g_commandHooked) {
    g_commandHooked = hook::Install("Menú", "comandos del menú principal", g_exeBase + kProcessCommandRva,
                                    kProcessCommandExpected, &ProcessCommandDetour, &g_originalProcessCommand);
  }
  if (g_originalProcessCommand && !g_openHooked) {
    g_openHooked = hook::Install("Menú", "abrir archivos de la interfaz", g_exeBase + kOpenFileRva, kOpenFileExpected,
                                 &OpenFileDetour, &g_originalOpenFile);
  }
}

bool Ready() { return g_patched; }

}  // namespace so::title_menu
