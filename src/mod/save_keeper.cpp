#include "mod/save_keeper.hpp"

#include "core/import_hook.hpp"
#include "core/log.hpp"
#include "mod/chaos_session.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace so::save_keeper {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxArchived = 40;  // Unos 6 MB.
constexpr auto kJustWritten = std::chrono::seconds(10);
constexpr int kMaxTries = 40;        // Unos 20 s.
constexpr std::string_view kSaveMagic = "1TAD";

std::optional<memory::Module> g_exe;
fs::path g_archive;
bool g_hooked = false;
int g_tries = 0;

std::mutex g_mutex;           // El juego guarda en su propio hilo.
fs::path g_campaignSave;      // La de antes de entrar a Chaos Squad, mientras la conservamos.

// El juego a veces escribe las rutas con el prefijo \\?\ y con barras normales.
fs::path CleanPath(std::wstring_view path) {
  if (path.starts_with(L"\\\\?\\")) {
    path.remove_prefix(4);
  }
  return fs::path(path).make_preferred();
}

// "Sunset_<fecha>.save". Los ajustes (Sunset_userprefs.save) no son una partida.
bool IsSaveFile(const fs::path& path) {
  const std::wstring name = path.filename().wstring();
  return name.starts_with(L"Sunset_") && name.ends_with(L".save") && name.find(L"userprefs") == std::wstring::npos;
}

// La misma suma de comprobación (CRC-64) que el juego pone en los últimos 8 bytes.
uint64_t Checksum(std::string_view data) {
  constexpr uint64_t kPolynomial = 0xC96C5795D7870F42;
  uint64_t sum = kPolynomial;  // El juego empieza con este mismo valor.
  for (const char byte : data) {
    sum ^= static_cast<uint8_t>(byte);
    for (int bit = 0; bit < 8; ++bit) {
      sum = (sum >> 1) ^ ((sum & 1) != 0 ? kPolynomial : 0);
    }
  }
  return sum;
}

// Está completa: ni vacía, ni cortada, ni dañada.
bool IsWhole(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::string data{std::istreambuf_iterator<char>(file), {}};
  uint64_t stored = 0;
  if (!data.starts_with(kSaveMagic) || data.size() <= sizeof(stored)) {
    return false;
  }
  const size_t bodySize = data.size() - sizeof(stored);
  std::memcpy(&stored, data.data() + bodySize, sizeof(stored));
  return stored == Checksum(std::string_view(data).substr(0, bodySize));
}

std::vector<fs::path> ListSaves(const fs::path& folder) {
  std::vector<fs::path> saves;
  std::error_code error;
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (IsSaveFile(it->path())) {
      saves.push_back(it->path());
    }
  }
  return saves;
}

// ¿Queda en la carpeta alguna partida completa además de estas?
bool HasWholeSaveBesides(const fs::path& folder, std::initializer_list<fs::path> excluded) {
  const auto saves = ListSaves(folder);
  return std::any_of(saves.begin(), saves.end(), [&](const fs::path& save) {
    return std::find(excluded.begin(), excluded.end(), save) == excluded.end() && IsWhole(save);
  });
}

// El nombre lleva la hora con segundos. Si el juego guarda dos veces en el mismo
// segundo (pasa al entrar a Chaos Squad), las dos usan el mismo archivo, y al borrar
// "la anterior" borra la que acaba de escribir.
bool IsLatestJustWritten(const fs::path& save) {
  std::error_code error;
  const auto written = fs::last_write_time(save, error);
  if (error || fs::file_time_type::clock::now() - written > kJustWritten) {
    return false;
  }
  const auto saves = ListSaves(save.parent_path());
  return std::none_of(saves.begin(), saves.end(),
                      [&](const fs::path& other) { return other != save && fs::last_write_time(other, error) > written; });
}

void RemoveOldest() {
  auto saves = ListSaves(g_archive);
  if (saves.size() <= kMaxArchived) {
    return;
  }
  std::error_code error;
  std::sort(saves.begin(), saves.end(),
            [&](const fs::path& a, const fs::path& b) { return fs::last_write_time(a, error) < fs::last_write_time(b, error); });
  for (size_t i = 0; i < saves.size() - kMaxArchived; ++i) {
    fs::remove(saves[i], error);
  }
}

// Copia y luego borra, porque las partidas y el juego pueden estar en discos
// distintos. Si la copia falla, la original se queda donde está.
void Archive(const fs::path& save) {
  std::error_code error;
  fs::create_directories(g_archive, error);
  fs::path target = g_archive / save.filename();
  for (int copy = 2; fs::exists(target, error); ++copy) {
    target = g_archive / (save.stem().wstring() + L"_" + std::to_wstring(copy) + L".save");
  }
  if (!CopyFileW(save.c_str(), target.c_str(), TRUE)) {
    log::Warn("[Partidas] No pude copiar {} (error {}); la dejo donde está", save.filename().string(), GetLastError());
    return;
  }
  DeleteFileW(save.c_str());
  log::Info("[Partidas] El juego borró {}; la guardé en SunsetOnline_partidas", target.filename().string());
  RemoveOldest();
}

void OnGameDeletes(const fs::path& save) {
  const std::scoped_lock lock(g_mutex);
  const std::string name = save.filename().string();
  if (IsLatestJustWritten(save)) {
    log::Warn("[Partidas] El juego quería borrar {}, que acaba de guardar; la conservo", name);
    return;
  }
  if (chaos_session::Active() && g_campaignSave.empty()) {
    g_campaignSave = save;
    log::Info("[Partidas] {} es tu campaña antes de Chaos Squad; la dejo en su carpeta", name);
    return;
  }
  if (!HasWholeSaveBesides(save.parent_path(), {save})) {
    log::Warn("[Partidas] El juego quería borrar {}, pero no queda otra partida completa; la conservo", name);
    return;
  }
  if (!chaos_session::Active() && !g_campaignSave.empty() && g_campaignSave != save &&
      HasWholeSaveBesides(save.parent_path(), {save, g_campaignSave})) {
    Archive(g_campaignSave);
    g_campaignSave.clear();
  }
  Archive(save);
  if (g_campaignSave == save) {
    g_campaignSave.clear();
  }
}

BOOL WINAPI DeleteFileDetour(LPCWSTR path) {
  if (path) {
    const fs::path save = CleanPath(path);
    std::error_code error;
    if (IsSaveFile(save) && fs::exists(save, error)) {
      OnGameDeletes(save);
      return TRUE;
    }
  }
  return DeleteFileW(path);
}

// El juego lista su carpeta de partidas y toma cada archivo por una partida. Steam
// deja ahí el suyo: salía como partida "corrompida" y podía cerrar el juego al guardar.
bool IsSteamFile(const WIN32_FIND_DATAW& found) {
  return std::wstring_view(found.cFileName) == L"steam_autocloud.vdf";
}

BOOL WINAPI FindNextFileDetour(HANDLE search, LPWIN32_FIND_DATAW found) {
  BOOL ok = FindNextFileW(search, found);
  while (ok && IsSteamFile(*found)) {
    ok = FindNextFileW(search, found);
  }
  return ok;
}

HANDLE WINAPI FindFirstFileDetour(LPCWSTR pattern, LPWIN32_FIND_DATAW found) {
  const HANDLE search = FindFirstFileW(pattern, found);
  if (search == INVALID_HANDLE_VALUE || !IsSteamFile(*found) || FindNextFileDetour(search, found)) {
    return search;
  }
  FindClose(search);  // No había nada más.
  SetLastError(ERROR_FILE_NOT_FOUND);
  return INVALID_HANDLE_VALUE;
}

bool Redirect(const char* name, const void* detour) {
  const auto* original = reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name));
  return hook::RedirectImport(*g_exe, original, detour) > 0;
}

}  // namespace

void Init(const memory::Module& exe, const fs::path& modFolder) {
  g_exe = exe;
  g_archive = modFolder / L"SunsetOnline_partidas";
}

void Tick() {
  if (g_hooked || !g_exe || g_tries >= kMaxTries) {
    return;
  }
  g_hooked = Redirect("DeleteFileW", reinterpret_cast<const void*>(&DeleteFileDetour));
  if (g_hooked) {
    log::Info("[Partidas] Protección lista: el juego ya no puede borrar tus partidas");
    const bool next = Redirect("FindNextFileW", reinterpret_cast<const void*>(&FindNextFileDetour));
    const bool first = Redirect("FindFirstFileW", reinterpret_cast<const void*>(&FindFirstFileDetour));
    if (next && first) {
      log::Info("[Partidas] El archivo de Steam ya no sale en la lista de partidas");
    } else {
      log::Warn("[Partidas] No pude ocultar el archivo de Steam de la lista de partidas");
    }
  } else if (++g_tries == kMaxTries) {
    log::Error("[Partidas] No encontré la función con la que el juego borra; tus partidas NO están protegidas");
  }
}

}  // namespace so::save_keeper
