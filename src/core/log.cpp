#include "core/log.hpp"

#include <windows.h>

#include <fstream>
#include <mutex>

namespace so::log {
namespace {

std::mutex g_mutex;
std::ofstream g_file;
Level g_minLevel = Level::Info;

const char* LevelName(Level level) {
  switch (level) {
    case Level::Debug: return "DEBUG";
    case Level::Info:  return "INFO ";
    case Level::Warn:  return "AVISO";
    case Level::Error: return "ERROR";
  }
  return "?????";
}

}  // namespace

void Init(const std::filesystem::path& file, Level minLevel) {
  std::lock_guard lock(g_mutex);
  g_minLevel = minLevel;
  // Cada vez que se abre el juego empieza un log limpio; el anterior queda al lado.
  std::filesystem::path previous = file;
  previous.replace_filename(file.stem().wstring() + L"_anterior.log");
  std::error_code ignored;  // La primera vez no hay log anterior.
  std::filesystem::rename(file, previous, ignored);
  g_file.open(file, std::ios::out | std::ios::trunc);
}

void Write(Level level, std::string_view message) {
  if (level < g_minLevel) {
    return;
  }

  SYSTEMTIME now;
  GetLocalTime(&now);
  const std::string line = std::format("[{:02}:{:02}:{:02}.{:03}] {} {}\n",
                                       now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
                                       LevelName(level), message);

  std::lock_guard lock(g_mutex);
  if (g_file.is_open()) {
    g_file << line;
    g_file.flush();  // Si el juego se cierra de golpe, no perdemos las últimas líneas.
  }
  OutputDebugStringA(line.c_str());
}

}  // namespace so::log
