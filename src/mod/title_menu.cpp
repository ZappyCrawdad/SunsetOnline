#include "mod/title_menu.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/scaleform.hpp"
#include "mod/chaos_session.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <span>
#include <string>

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
// Los archivos que ya están en memoria (ScaleformMemoryFile).
constexpr uintptr_t kMemoryFileVtableRva = 0x28FBA78;
struct MemoryFile {
  uintptr_t vtable;
  uint64_t references;
  void* resource;
  uint8_t* data;
  uint64_t size;
};

// --- Comandos del menú principal ---------------------------------------------
constexpr uintptr_t kProcessCommandRva = 0x5159D0;
constexpr std::array<uint8_t, 15> kProcessCommandExpected{
    0x4C, 0x8B, 0xDC,                          // mov r11, rsp
    0x55,                                      // push rbp
    0x49, 0x8D, 0x6B, 0xA1,                    // lea rbp, [r11-0x5F]
    0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00,  // sub rsp, 0x90
};
constexpr uint32_t kPlayChaos = CommandHash("PLAY_CHAOS");
constexpr uint32_t kStartCampaign = CommandHash("startCampaign");
constexpr uint32_t kLoadSave = CommandHash("titleLoadSave");
constexpr uint32_t kClose = CommandHash("close");

// --- El cambio en title.gfx --------------------------------------------------
// Principio de TitleMenu.UpdatePlayAsData(), en el código de ActionScript 3.
// Con partidas guardadas, la lista es: Continuar, Nueva partida, Cargar partida.
// Para que quepa una opción más sin cambiar el tamaño del archivo, quitamos las
// marcas de depuración (números de línea), que no hacen nada.
constexpr std::array<uint8_t, 137> kListOriginal{
    0xF1, 0x9F, 0x28, 0xF0, 0x89, 0x04, 0xD0, 0x30, 0xEF, 0x01, 0xEC, 0x28, 0x00, 0x89, 0x04, 0xEF, 0x01, 0xED,
    0x28, 0x01, 0x8C, 0x04, 0xF0, 0x8C, 0x04, 0x5D, 0x0B, 0x4A, 0x0B, 0x00, 0x80, 0x0B, 0xD6, 0xF0, 0x8E, 0x04,
    0xD0, 0x66, 0xF8, 0x09, 0x66, 0x83, 0x01, 0x24, 0x00, 0x0E, 0x58, 0x00, 0x00, 0xF0, 0x90, 0x04, 0xD2, 0x2C,
    0xBB, 0x09, 0xD0, 0x66, 0xDD, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9D, 0x0A, 0x55,
    0x03, 0x4F, 0xB6, 0x10, 0x01, 0xF0, 0x91, 0x04, 0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xDC, 0x09, 0x2C, 0xEB,
    0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9A, 0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01, 0xF0, 0x92, 0x04,
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xE5, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x99,
    0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01, 0x10, 0x1C, 0x00, 0x00,
};
constexpr std::array<uint8_t, 137> kListWithChaos{
    // lista nueva
    0xD0, 0x30, 0x5D, 0x0B, 0x4A, 0x0B, 0x00, 0x80, 0x0B, 0xD6,
    // si hay partidas guardadas...
    0xD0, 0x66, 0xF8, 0x09, 0x66, 0x83, 0x01, 0x24, 0x00, 0x0E, 0x72, 0x00, 0x00,
    // {label: LOC_CONTINUE_GAME, externMethodName: null, func: ContinueGame}
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xDD, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9D,
    0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01,
    // {label: LOC_PLAY_CHAOS_SQUAD, externMethodName: 'PLAY_CHAOS', func: null}   <- la nueva
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xDE, 0x09, 0x2C, 0xEB, 0x28, 0x2C, 0xCF, 0x11, 0x2C, 0xDA, 0x0B, 0x20,
    0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01,
    // {label: LOC_NEW_GAME, ..., func: ToNewSaveSlots}
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xDC, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9A,
    0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01,
    // {label: LOC_LOAD_GAME, ..., func: ToLoadSaveSlots}
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xE5, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x99,
    0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01,
    // relleno (no hace nada) y salto al resto de la función
    0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x10, 0x1C, 0x00, 0x00,
};
// playAsList.itemsToShow: cuántas opciones se ven a la vez, de 5 a 6.
constexpr std::array<uint8_t, 9> kVisibleOriginal{0xD0, 0x66, 0xC8, 0x09, 0x24, 0x05, 0x61, 0xA5, 0x06};
constexpr std::array<uint8_t, 9> kVisibleSix{0xD0, 0x66, 0xC8, 0x09, 0x24, 0x06, 0x61, 0xA5, 0x06};

uintptr_t g_exeBase = 0;
bool g_openHooked = false;
bool g_commandHooked = false;
std::atomic<bool> g_patched{false};

using OpenFileFn = void* (*)(void* opener, const char* path, int flags, int mode);
OpenFileFn g_originalOpenFile = nullptr;
game::scaleform::ProcessCommandFn g_originalProcessCommand = nullptr;

// Busca `original` en el archivo y lo cambia por `replacement` (mismo tamaño).
// También es un éxito si ya estaba cambiado de una vez anterior.
bool ReplaceInFile(std::span<uint8_t> file, std::span<const uint8_t> original, std::span<const uint8_t> replacement) {
  const auto found = std::ranges::search(file, original);
  if (found.empty()) {
    return !std::ranges::search(file, replacement).empty();
  }
  return memory::SafeWrite(reinterpret_cast<uintptr_t>(&*found.begin()), replacement.data(), replacement.size());
}

bool IsTitleMenu(const char* path) {
  std::string name(path);
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::ranges::replace(name, '/', '\\');
  return name.ends_with("\\title.gfx") || name.ends_with("\\title.swf");
}

void PatchTitleMenu(void* opened) {
  auto* file = static_cast<MemoryFile*>(opened);
  if (file->vtable != g_exeBase + kMemoryFileVtableRva || !file->data || file->size == 0) {
    log::Warn("[Menú] El menú principal no se abrió desde la memoria; no puedo agregar la opción");
    return;
  }
  const std::span<uint8_t> bytes(file->data, static_cast<size_t>(file->size));
  if (!ReplaceInFile(bytes, kListOriginal, kListWithChaos)) {
    log::Warn("[Menú] El menú principal no es el que esperaba ({} bytes); no agrego la opción", file->size);
    return;
  }
  if (!ReplaceInFile(bytes, kVisibleOriginal, kVisibleSix)) {
    log::Warn("[Menú] No pude ampliar la lista a 6 opciones; quizá haya que bajar para ver la última");
  }
  g_patched = true;
  log::Info("[Menú] Opción de Chaos Squad agregada al menú principal");
}

void* OpenFileDetour(void* opener, const char* path, int flags, int mode) {
  void* file = g_originalOpenFile(opener, path, flags, mode);
  if (file && path && chaos_session::Enabled() && IsTitleMenu(path)) {
    PatchTitleMenu(file);
  }
  return file;
}

// Lo mismo que hace el menú al elegir "Continuar": empezar y cerrarse.
void PlayChaos(void* menu) {
  log::Info("[Menú] El jugador eligió jugar Chaos Squad");
  chaos_session::Request();
  g_originalProcessCommand(menu, kStartCampaign, nullptr, 0);
  const Value self = Value::FromText(static_cast<const char*>(menu) + game::scaleform::kScreenNameOffset);
  g_originalProcessCommand(menu, kClose, &self, 1);
}

void ProcessCommandDetour(void* menu, uint32_t command, const Value* args, uint32_t count) {
  if (command == kPlayChaos) {
    PlayChaos(menu);
    return;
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
