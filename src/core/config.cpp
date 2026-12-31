#include "core/config.hpp"

#include <windows.h>

#include <algorithm>
#include <string>

namespace so {
namespace {

std::filesystem::path g_iniFile;
int g_instance = 1;

void Save(const std::wstring& key, int value) {
  if (!WritePrivateProfileStringW(L"experimental", key.c_str(), std::to_wstring(value).c_str(), g_iniFile.c_str())) {
    log::Warn("[Ajustes] No pude guardar el cambio en SunsetOnline.ini (error {}); vale hasta cerrar el juego",
              GetLastError());
  }
}

}  // namespace

Config Config::Load(const std::filesystem::path& iniFile, int instance) {
  g_iniFile = iniFile;
  g_instance = instance;
  Config cfg;
  const wchar_t* path = iniFile.c_str();

  const int level = GetPrivateProfileIntW(L"general", L"log_level", static_cast<int>(cfg.logLevel), path);
  cfg.logLevel = static_cast<log::Level>(std::clamp(level, 0, 3));

  cfg.watchGlobals = GetPrivateProfileIntW(L"debug", L"watch_globals", cfg.watchGlobals ? 1 : 0, path) != 0;
  cfg.watchIntervalMs = std::max(50, static_cast<int>(
      GetPrivateProfileIntW(L"debug", L"watch_interval_ms", cfg.watchIntervalMs, path)));
  cfg.watchNetwork = GetPrivateProfileIntW(L"debug", L"watch_network", cfg.watchNetwork ? 1 : 0, path) != 0;
  cfg.spySockets = GetPrivateProfileIntW(L"debug", L"spy_sockets", cfg.spySockets ? 1 : 0, path) != 0;
  cfg.forceDebugFrontend =
      GetPrivateProfileIntW(L"experimental", L"force_debug_frontend", cfg.forceDebugFrontend ? 1 : 0, path) != 0;
  const int baseRole = GetPrivateProfileIntW(L"experimental", L"lan_role", cfg.lanRole, path);
  const std::wstring instanceKey = L"lan_role_" + std::to_wstring(instance);
  cfg.lanRole = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"experimental", instanceKey.c_str(), baseRole, path)), 0, 5);
  cfg.autoJoin = GetPrivateProfileIntW(L"pruebas", L"union_automatica", cfg.autoJoin ? 1 : 0, path) != 0;
  const int baseChaos = GetPrivateProfileIntW(L"experimental", L"chaos_squad", cfg.chaosSquad ? 1 : 0, path);
  const std::wstring chaosKey = L"chaos_squad_" + std::to_wstring(instance);
  cfg.chaosSquad = GetPrivateProfileIntW(L"experimental", chaosKey.c_str(), baseChaos, path) != 0;
  cfg.chaosArea = std::max(0, static_cast<int>(GetPrivateProfileIntW(L"experimental", L"chaos_area", 0, path)));
  cfg.ownSaves = GetPrivateProfileIntW(L"partidas", L"carpeta_propia", cfg.ownSaves ? 1 : 0, path) != 0;
  cfg.biggerTables = GetPrivateProfileIntW(L"general", L"tablas_grandes", cfg.biggerTables ? 1 : 0, path) != 0;
  cfg.steamInvites = GetPrivateProfileIntW(L"steam", L"invitaciones", cfg.steamInvites ? 1 : 0, path) != 0;
  return cfg;
}

void SaveLanRole(int role) {
  // La segunda copia del juego tiene su propio ajuste: no cambia el de la primera.
  Save(g_instance == 1 ? L"lan_role" : L"lan_role_" + std::to_wstring(g_instance), role);
}

void SaveChaosArea(int area) { Save(L"chaos_area", area); }

}  // namespace so
