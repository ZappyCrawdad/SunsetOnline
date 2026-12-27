#pragma once

// Registro de eventos en un archivo de texto (SunsetOnline.log).
// Uso: so::log::Info("Valor: {}", 42);

#include <filesystem>
#include <format>
#include <string_view>

namespace so::log {

enum class Level { Debug = 0, Info = 1, Warn = 2, Error = 3 };

void Init(const std::filesystem::path& file, Level minLevel);
void Write(Level level, std::string_view message);

template <class... Args>
void Debug(std::format_string<Args...> fmt, Args&&... args) {
  Write(Level::Debug, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void Info(std::format_string<Args...> fmt, Args&&... args) {
  Write(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void Warn(std::format_string<Args...> fmt, Args&&... args) {
  Write(Level::Warn, std::format(fmt, std::forward<Args>(args)...));
}

template <class... Args>
void Error(std::format_string<Args...> fmt, Args&&... args) {
  Write(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace so::log
