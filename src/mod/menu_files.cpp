#include "mod/menu_files.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/ui_file.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <list>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace so::menu_files {
namespace {

// IGFileOpener::OpenFile(abridor, ruta, opciones, modo) -> archivo.
constexpr uintptr_t kOpenFileRva = 0x194BA50;
constexpr std::array<uint8_t, 9> kOpenFileExpected{
    0x40, 0x53,                                // push rbx
    0x48, 0x81, 0xEC, 0x50, 0x02, 0x00, 0x00,  // sub rsp, 0x250
};
using OpenFileFn = void* (*)(void* opener, const char* path, int flags, int mode);

struct Entry {
  Patch patch;
  // El menú ya modificado. Se prepara una vez y no se vuelve a tocar, porque el
  // juego puede seguir leyéndolo.
  game::flash::Bytes bytes;
  bool applied = false;
};

uintptr_t g_exeBase = 0;
bool g_hooked = false;
OpenFileFn g_originalOpenFile = nullptr;
std::mutex g_mutex;
std::vector<std::pair<std::string, void (*)()>> g_watchers;
std::list<Entry> g_entries;  // Lista: las direcciones no cambian al agregar.

std::string MenuName(const char* path) {
  std::string name(path);
  std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (const size_t slash = name.find_last_of("\\/"); slash != std::string::npos) {
    name.erase(0, slash + 1);
  }
  for (std::string_view extension : {".gfx", ".swf"}) {
    if (name.ends_with(extension)) {
      name.resize(name.size() - extension.size());
      return name;
    }
  }
  return {};  // No es un menú.
}

Entry* Find(const std::string& name) {
  const auto found = std::ranges::find(g_entries, name, [](const Entry& entry) { return entry.patch.file; });
  return found == g_entries.end() ? nullptr : &*found;
}

bool Prepare(Entry& entry, void* file) {
  auto bytes = game::ui_file::ReadAll(file);
  if (!bytes) {
    log::Warn("[Menú] No pude leer {}; queda como estaba", entry.patch.file);
    return false;
  }
  if (!entry.patch.apply(*bytes)) {
    log::Warn("[Menú] {} no es el que esperaba ({} bytes); queda como estaba", entry.patch.file, bytes->size());
    return false;
  }
  entry.bytes = std::move(*bytes);
  return true;
}

void* OpenFileDetour(void* opener, const char* path, int flags, int mode) {
  void* file = g_originalOpenFile(opener, path, flags, mode);
  if (!file || !path) {
    return file;
  }
  const std::string name = MenuName(path);
  for (const auto& [watched, onOpen] : g_watchers) {
    if (watched == name) {
      onOpen();
    }
  }
  std::lock_guard lock(g_mutex);
  Entry* entry = name.empty() ? nullptr : Find(name);
  if (!entry) {
    return file;
  }
  const bool ready = !entry->bytes.empty() || Prepare(*entry, file);
  void* ours = ready ? game::ui_file::CreateFromMemory(g_exeBase, entry->bytes) : nullptr;
  game::ui_file::Release(g_exeBase, file);
  if (!ours) {
    // Quizá leímos una parte: el juego necesita el archivo desde el principio.
    return g_originalOpenFile(opener, path, flags, mode);
  }
  if (!entry->applied) {
    entry->applied = true;
    log::Info("[Menú] {}: {} ({} bytes)", entry->patch.file, entry->patch.description, entry->bytes.size());
  }
  return ours;
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Menú", "abrir archivos de la interfaz", g_exeBase + kOpenFileRva, kOpenFileExpected,
                             &OpenFileDetour, &g_originalOpenFile);
  }
}

void Watch(std::string file, void (*onOpen)()) { g_watchers.emplace_back(std::move(file), onOpen); }

void Register(Patch patch) {
  std::lock_guard lock(g_mutex);
  g_entries.push_back({std::move(patch), {}, false});
}

bool Applied(const std::string& file) {
  std::lock_guard lock(g_mutex);
  const Entry* entry = Find(file);
  return entry && entry->applied;
}

}  // namespace so::menu_files
