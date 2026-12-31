#include "mod/save_keeper.hpp"

#include "core/import_hook.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/save_folder.hpp"
#include "game/saves.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/session_saves.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace so::save_keeper {
namespace {

namespace fs = std::filesystem;
namespace save_folder = game::save_folder;

constexpr auto kJustWritten = std::chrono::seconds(10);
constexpr int kMaxTries = 40;  // Unos 20 s.

std::optional<memory::Module> g_exe;
fs::path g_archive;
fs::path g_backups;
bool g_hooked = false;
bool g_backedUp = false;
int g_tries = 0;

std::mutex g_mutex;  // El juego guarda en su propio hilo.
std::map<HANDLE, fs::path> g_searches;  // Qué carpeta recorre cada búsqueda del juego.

// El juego a veces escribe las rutas con el prefijo \\?\ y con barras normales.
fs::path CleanPath(std::wstring_view path) {
  if (path.starts_with(L"\\\\?\\")) {
    path.remove_prefix(4);
  }
  return fs::path(path).make_preferred();
}

// Por aquí pasan todos los archivos que abre el juego: descartamos los demás cuanto antes.
std::optional<fs::path> AsSave(LPCWSTR path) {
  if (!path || !std::wstring_view(path).ends_with(L".save")) {
    return std::nullopt;
  }
  fs::path save = CleanPath(path);
  return save_folder::IsSave(save) ? std::optional(std::move(save)) : std::nullopt;
}

bool InMainMenu() { return game::IsCurrentMode(*g_exe, game::GameMode::Lobby); }

// ¿Queda en la carpeta alguna partida completa además de esta?
bool HasOtherWholeSave(const fs::path& save) {
  const auto saves = save_folder::List(save.parent_path());
  return std::ranges::any_of(saves, [&](const fs::path& other) { return other != save && save_folder::IsWhole(other); });
}

// El nombre lleva la hora con segundos. Si el juego guarda dos veces en el mismo segundo,
// las dos usan el mismo archivo, y al borrar "la anterior" borra la que acaba de escribir.
bool IsLatestJustWritten(const fs::path& save) {
  std::error_code error;
  const auto written = fs::last_write_time(save, error);
  if (error || fs::file_time_type::clock::now() - written > kJustWritten) {
    return false;
  }
  return std::ranges::none_of(save_folder::List(save.parent_path()), [&](const fs::path& other) {
    return other != save && fs::last_write_time(other, error) > written;
  });
}

// Dónde leer una partida. En el menú principal la sesión ya terminó, y el juego puede recordar
// una que ya no está: sin esto, "Continuar" no la encontraba y empezaba una partida desde cero.
fs::path WhereToRead(const fs::path& save) {
  if (!InMainMenu()) {
    return session_saves::WhereToRead(save);
  }
  session_saves::End();
  std::error_code error;
  if (fs::exists(save, error)) {
    return save;
  }
  const auto newest = save_folder::NewestWhole(save.parent_path());
  if (newest) {
    log::Warn("[Partidas] El juego busca {}, que ya no está; le doy la más reciente: {}", save.filename().string(),
              newest->filename().string());
  }
  return newest.value_or(save);
}

HANDLE WINAPI CreateFileDetour(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition,
                               DWORD flags, HANDLE model) {
  const auto save = AsSave(path);
  if (!save) {
    return CreateFileW(path, access, share, security, disposition, flags, model);
  }
  const std::scoped_lock lock(g_mutex);
  const bool writes = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
  const fs::path target = writes ? session_saves::WhereToWrite(*save) : WhereToRead(*save);
  std::error_code error;
  if (disposition == CREATE_ALWAYS && !session_saves::Active() && fs::exists(target, error)) {
    save_folder::CopyToArchive(target, g_archive);  // Está a punto de escribir encima.
  }
  return CreateFileW(target.c_str(), access, share, security, disposition, flags, model);
}

DWORD WINAPI GetFileAttributesDetour(LPCWSTR path) {
  if (const auto save = AsSave(path)) {
    const std::scoped_lock lock(g_mutex);
    return GetFileAttributesW(WhereToRead(*save).c_str());
  }
  return GetFileAttributesW(path);
}

BOOL WINAPI GetFileAttributesExDetour(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info) {
  if (const auto save = AsSave(path)) {
    const std::scoped_lock lock(g_mutex);
    return GetFileAttributesExW(WhereToRead(*save).c_str(), level, info);
  }
  return GetFileAttributesExW(path, level, info);
}

void OnGameDeletes(const fs::path& save) {
  const std::string name = save.filename().string();
  if (IsLatestJustWritten(save)) {
    log::Warn("[Partidas] El juego quería borrar {}, que acaba de guardar; la conservo", name);
  } else if (!HasOtherWholeSave(save)) {
    log::Warn("[Partidas] El juego quería borrar {}, pero no queda otra partida completa; la conservo", name);
  } else if (save_folder::MoveToArchive(save, g_archive)) {
    log::Info("[Partidas] El juego borró {}; la guardé en SunsetOnline_partidas", name);
  } else {
    log::Warn("[Partidas] No pude mover {}; la dejo donde está", name);
  }
}

BOOL WINAPI DeleteFileDetour(LPCWSTR path) {
  const auto save = AsSave(path);
  if (!save) {
    return DeleteFileW(path);
  }
  const std::scoped_lock lock(g_mutex);
  std::error_code error;
  if (session_saves::Active()) {
    session_saves::OnGameDeletes(*save);
  } else if (fs::exists(*save, error)) {
    OnGameDeletes(*save);
  }
  return TRUE;
}

// El juego lista su carpeta y toma cada archivo por una partida. Steam deja ahí el suyo: salía
// como partida "corrompida" y podía cerrar el juego. Las dañadas de verdad tampoco sirven.
bool IsHidden(const fs::path& folder, const WIN32_FIND_DATAW& found) {
  const std::wstring_view name = found.cFileName;
  return name == L"steam_autocloud.vdf" || (save_folder::IsSave(name) && save_folder::IsDamaged(folder / name));
}

BOOL SkipHidden(HANDLE search, const fs::path& folder, LPWIN32_FIND_DATAW found) {
  while (IsHidden(folder, *found)) {
    log::Info("[Partidas] {} no sale en la lista: no es una partida completa", fs::path(found->cFileName).string());
    if (!FindNextFileW(search, found)) {
      return FALSE;
    }
  }
  return TRUE;
}

BOOL WINAPI FindNextFileDetour(HANDLE search, LPWIN32_FIND_DATAW found) {
  const std::scoped_lock lock(g_mutex);
  if (!FindNextFileW(search, found)) {
    const DWORD error = GetLastError();
    g_searches.erase(search);
    SetLastError(error);
    return FALSE;
  }
  const auto folder = g_searches.find(search);
  return folder == g_searches.end() || SkipHidden(search, folder->second, found);
}

HANDLE WINAPI FindFirstFileDetour(LPCWSTR pattern, LPWIN32_FIND_DATAW found) {
  const fs::path folder = pattern ? CleanPath(pattern).parent_path() : fs::path{};
  if (folder.parent_path().filename() != L"Saves") {  // "...\Saves\<usuario>\*"
    return FindFirstFileW(pattern, found);
  }
  const std::scoped_lock lock(g_mutex);
  if (InMainMenu()) {
    session_saves::End();  // La lista tiene que salir ya con tu partida unida.
  }
  const HANDLE search = FindFirstFileW(pattern, found);
  if (search == INVALID_HANDLE_VALUE) {
    return search;
  }
  if (SkipHidden(search, folder, found)) {
    g_searches.insert_or_assign(search, folder);
    return search;
  }
  FindClose(search);  // No había nada más.
  SetLastError(ERROR_FILE_NOT_FOUND);
  return INVALID_HANDLE_VALUE;
}

// En la partida de otro o en Pelotón Caos el juego guarda aparte. Una vez empezada, la sesión
// dura hasta el menú principal: si se corta la conexión, el mundo sigue sin ser el tuyo.
void OnFrame() {
  if (!g_hooked || game::saves::Busy(g_exe->base)) {
    return;  // Que termine lo que está escribiendo donde lo empezó.
  }
  const std::scoped_lock lock(g_mutex);
  if (session_saves::Active()) {
    if (InMainMenu()) {
      session_saves::End();
    }
    return;
  }
  const bool inWorld = game::IsCurrentMode(*g_exe, game::GameMode::Loading) || game::IsCurrentMode(*g_exe, game::GameMode::Gameplay);
  if (inWorld && (chaos_session::Active() || game::session::IsGuest(g_exe->base))) {
    if (const auto folder = game::saves::Folder(g_exe->base)) {
      session_saves::Begin(*folder);
    }
  }
}

bool Redirect(const char* name, const void* detour) {
  const auto* original = reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name));
  return hook::RedirectImport(*g_exe, original, detour) > 0;
}

bool InstallDetours() {
  // Primero el de borrar: es el que protege tus partidas.
  if (!Redirect("DeleteFileW", reinterpret_cast<const void*>(&DeleteFileDetour))) {
    return false;
  }
  const bool all = Redirect("CreateFileW", reinterpret_cast<const void*>(&CreateFileDetour)) &
                   Redirect("GetFileAttributesW", reinterpret_cast<const void*>(&GetFileAttributesDetour)) &
                   Redirect("GetFileAttributesExW", reinterpret_cast<const void*>(&GetFileAttributesExDetour)) &
                   Redirect("FindNextFileW", reinterpret_cast<const void*>(&FindNextFileDetour)) &
                   Redirect("FindFirstFileW", reinterpret_cast<const void*>(&FindFirstFileDetour));
  if (all) {
    log::Info("[Partidas] Protección lista: el juego ya no puede borrar ni pisar tus partidas");
  } else {
    log::Error("[Partidas] Faltan funciones por vigilar; al jugar con otros se guardará como siempre");
  }
  return all;
}

void BackUpOnce() {
  const auto folder = game::saves::Folder(g_exe->base);
  if (g_backedUp || !folder) {
    return;
  }
  g_backedUp = true;
  SYSTEMTIME now;
  GetLocalTime(&now);
  const std::string date = std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", now.wYear, now.wMonth, now.wDay, now.wHour,
                                       now.wMinute, now.wSecond);
  if (const auto copy = save_folder::BackUp(*folder, g_backups, date)) {
    log::Info("[Partidas] Respaldo de tus partidas en SunsetOnline_respaldos\\{}", copy->filename().string());
  }
}

}  // namespace

void Init(const memory::Module& exe, const fs::path& modFolder, int instance) {
  g_exe = exe;
  g_archive = modFolder / L"SunsetOnline_partidas";
  g_backups = modFolder / L"SunsetOnline_respaldos";
  // Cada copia del juego abierta a la vez tiene su propia sesión.
  const std::wstring suffix = instance == 1 ? L"" : L"_" + std::to_wstring(instance);
  session_saves::Init(modFolder / (L"SunsetOnline_sesion" + suffix), g_archive);
  session_saves::Recover();
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_exe) {
    return;
  }
  BackUpOnce();
  if (g_hooked || g_tries >= kMaxTries) {
    return;
  }
  g_hooked = InstallDetours();
  if (!g_hooked && ++g_tries == kMaxTries) {
    log::Error("[Partidas] No encontré las funciones con las que el juego guarda; tus partidas NO están protegidas");
  }
}

}  // namespace so::save_keeper
