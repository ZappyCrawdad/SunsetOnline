#include "mod/chaos_session.hpp"

#include <atomic>

namespace so::chaos_session {
namespace {

using OptionalMode = std::optional<Mode>;

std::atomic<bool> g_enabled{false};
std::atomic<OptionalMode> g_requested{};
std::atomic<OptionalMode> g_active{};

}  // namespace

const char* ModeName(Mode mode) {
  switch (mode) {
    case Mode::ChaosSquad:
      return "Pelotón Caos";
    case Mode::OpenWorld:
      return "Mundo abierto";
    case Mode::NightDefense:
      return "Defensa Nocturna";
  }
  return "desconocido";
}

void Init(bool enabled) { g_enabled = enabled; }
bool Enabled() { return g_enabled; }

void Request(Mode mode) { g_requested = mode; }
void CancelRequest() { g_requested = std::nullopt; }
std::optional<Mode> TakeRequest() { return g_requested.exchange(std::nullopt); }

void SetActive(std::optional<Mode> mode) { g_active = mode; }
bool Active() { return g_active.load().has_value(); }
bool Playing(Mode mode) { return g_active.load() == mode; }

}  // namespace so::chaos_session
