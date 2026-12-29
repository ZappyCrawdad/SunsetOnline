#include "mod/own_saves.hpp"

#include "core/import_hook.hpp"
#include "core/log.hpp"

#include <windows.h>

#include <algorithm>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace so::own_saves {
namespace {

namespace fs = std::filesystem;

// La ruta que el juego arma al arrancar: "<perfil>\Sunset\Saves\<usuario>\".
constexpr uintptr_t kSavePathRva = 0x42ABC90;
constexpr size_t kSavePathLength = 0x200;  // En letras; el juego reserva 0x400 bytes.
constexpr std::wstring_view kSavesFolder = L"\\Sunset\\Saves\\";

using GetFolderPathFn = HRESULT(WINAPI*)(HWND, int, HANDLE, DWORD, LPWSTR);

std::optional<memory::Module> g_exe;
fs::path g_profile;  // Lo que el juego cree que es tu perfil de Windows.
GetFolderPathFn g_originalGetFolderPath = nullptr;
std::once_flag g_copied;

fs::path SavesIn(const fs::path& profile) { return profile / L"Sunset" / L"Saves"; }

bool IsUserFolder(const fs::path& path) {
  const std::wstring name = path.filename().wstring();
  return !name.empty() && std::ranges::all_of(name, [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

// Copia tus partidas la primera vez. Nunca escribe en la carpeta original.
void CopyExisting(const fs::path& original) {
  std::error_code error;
  const fs::path target = SavesIn(g_profile);
  if (fs::exists(target, error)) {
    return;  // Esta copia del juego ya tiene las suyas.
  }
  int files = 0;
  int failed = 0;
  fs::create_directories(target, error);
  for (fs::directory_iterator user(original, error), end; !error && user != end; user.increment(error)) {
    if (!IsUserFolder(user->path())) {
      continue;
    }
    std::error_code ignored;
    fs::create_directories(target / user->path().filename(), ignored);
    for (fs::directory_iterator file(user->path(), ignored); !ignored && file != end; file.increment(ignored)) {
      if (file->path().extension() == L".save") {
        const fs::path copy = target / user->path().filename() / file->path().filename();
        (CopyFileW(file->path().c_str(), copy.c_str(), TRUE) ? files : failed) += 1;
      }
    }
  }
  log::Info("[Partidas] Primera vez: copié {} archivos de tu partida original (fallaron {})", files, failed);
}

HRESULT WINAPI GetFolderPathDetour(HWND window, int folder, HANDLE token, DWORD flags, LPWSTR path) {
  const HRESULT result = g_originalGetFolderPath(window, folder, token, flags, path);
  if (!path) {
    return result;
  }
  if (SUCCEEDED(result)) {
    std::call_once(g_copied, [&] { CopyExisting(SavesIn(path)); });
  }
  wcscpy_s(path, MAX_PATH, g_profile.c_str());
  return S_OK;
}

}  // namespace

void Init(const memory::Module& exe, const fs::path& modFolder) {
  g_exe = exe;
  g_profile = modFolder / L"SunsetOnline_perfil";
  if (g_profile.wstring().size() + kSavesFolder.size() + 32 >= MAX_PATH) {
    log::Warn("[Partidas] La ruta del juego es muy larga; el juego puede no encontrar su carpeta de partidas");
  }
  const HMODULE shell = GetModuleHandleW(L"shell32.dll");
  const auto address = shell ? GetProcAddress(shell, "SHGetFolderPathW") : nullptr;
  g_originalGetFolderPath = reinterpret_cast<GetFolderPathFn>(reinterpret_cast<void*>(address));
  if (hook::RedirectImport(exe, reinterpret_cast<const void*>(address), reinterpret_cast<const void*>(&GetFolderPathDetour)) > 0) {
    log::Info("[Partidas] El juego usa su propia carpeta: SunsetOnline_perfil. Tu partida original solo se copia");
  } else {
    log::Warn("[Partidas] No encontré dónde pregunta el juego por tu perfil; corregiré la ruta cuando la arme");
  }
}

void Tick() {
  if (!g_exe) {
    return;
  }
  wchar_t current[kSavePathLength] = {};
  const uintptr_t address = g_exe->base + kSavePathRva;
  if (!memory::SafeCopy(address, current, sizeof(current) - sizeof(wchar_t))) {
    return;
  }
  const std::wstring_view path(current);
  const size_t saves = path.find(kSavesFolder);
  if (saves == std::wstring_view::npos || path.substr(0, saves) == g_profile.wstring()) {
    return;
  }
  CopyExisting(SavesIn(path.substr(0, saves)));
  const std::wstring fixed = g_profile.wstring() + std::wstring(path.substr(saves));
  std::error_code ignored;
  fs::create_directories(fixed, ignored);
  std::copy_n(fixed.c_str(), fixed.size() + 1, reinterpret_cast<wchar_t*>(address));
  log::Warn("[Partidas] El juego ya había elegido la carpeta original; la cambié por la suya");
}

}  // namespace so::own_saves
