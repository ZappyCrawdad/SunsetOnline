#include "game/game_info.hpp"

#include <windows.h>

namespace so::game {
namespace {

constexpr KnownGlobal kGlobals[] = {
    {"g_unlockChaosSquad", 0x3C677D0, 1},
    {"g_gameMode",         0x3C45D0C, 4},
    {"g_autoHost",         0x3C45CF8, 1},
    {"g_autoJoin",         0x3C45CF9, 1},
    {"g_autoNetworkGame",  0x3C45D04, 1},
    {"g_lanMode",          0x3190034, 1},
};

}  // namespace

std::span<const KnownGlobal> KnownGlobals() {
  return kGlobals;
}

uint32_t ExeTimestamp(const memory::Module& module) {
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module.base);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(module.base + dos->e_lfanew);
  return nt->FileHeader.TimeDateStamp;
}

bool IsCurrentMode(const memory::Module& exe, GameMode mode) {
  const uintptr_t control = exe.base + kModeControlRva;
  const uintptr_t slot = control + kModeTableOffset + static_cast<uintptr_t>(mode) * sizeof(uintptr_t);
  const auto wanted = memory::SafeRead<uintptr_t>(slot);
  const auto current = memory::SafeRead<uintptr_t>(control + kCurrentModeOffset);
  return wanted && current && *current != 0 && *current == *wanted;
}

bool IsSupportedVersion(const memory::Module& module) {
  return ExeTimestamp(module) == kSupportedTimestamp;
}

}  // namespace so::game
