#include "mod/chaos_squad.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"

#include <array>
#include <cstdint>

namespace so {
namespace {

// --- Direcciones (RVA) en Sunset.exe -----------------------------------------
// ModeLobby_StartGame(ModeLobby* lobby, int gameType, bool showPrompt).
constexpr uintptr_t kStartGameRva = 0x2BB560;
// Sus primeros 14 bytes, que copiamos al trampolín (ninguno es relativo).
constexpr std::array<uint8_t, 14> kStartGameExpected{
    0x48, 0x89, 0x74, 0x24, 0x18,  // mov [rsp+0x18], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x30,        // sub rsp, 0x30
    0x83, 0x79, 0x14, 0x07,        // cmp dword [rcx+0x14], 7
};
// WorldList_GetWorld(lista, índice, tipo): el mundo nº `índice` del tipo dado.
constexpr uintptr_t kGetWorldRva = 0x12AB610;
constexpr uintptr_t kWorldListRva = 0x353A0E8;  // La lista global de mundos.
// GetGameType(): el tipo de partida actual (0 campaña, 1 Chaos Squad).
constexpr uintptr_t kGetGameTypeRva = 0x12AA140;

constexpr int kGameTypeCampaign = 0;
constexpr int kGameTypeChaosSquad = 1;

using StartGameFn = void (*)(void* lobby, int gameType, bool showPrompt);
using GetWorldFn = void* (*)(void* worldList, int index, int gameType);
using GetGameTypeFn = int (*)();

uintptr_t g_exeBase = 0;
bool g_enabled = false;
StartGameFn g_originalStartGame = nullptr;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

const char* GameTypeName(int type) {
  switch (type) {
    case kGameTypeCampaign:
      return "campaña";
    case kGameTypeChaosSquad:
      return "Chaos Squad";
    default:
      return "desconocido";
  }
}

// El juego llama aquí (en su propio hilo) cuando va a empezar una partida.
void StartGameDetour(void* lobby, int gameType, bool showPrompt) {
  log::Info("[Chaos] El juego va a empezar una partida de tipo {} ({})", gameType, GameTypeName(gameType));
  if (g_enabled && gameType == kGameTypeCampaign) {
    void* worldList = reinterpret_cast<void*>(g_exeBase + kWorldListRva);
    void* world = GameFunction<GetWorldFn>(kGetWorldRva)(worldList, 0, kGameTypeChaosSquad);
    if (world) {
      log::Info("[Chaos] Hay mundo de Chaos Squad (0x{:X}); cambio la partida a Chaos Squad",
                reinterpret_cast<uintptr_t>(world));
      gameType = kGameTypeChaosSquad;
    } else {
      log::Warn("[Chaos] El juego no tiene ningún mundo de Chaos Squad cargado; sigo con la campaña");
    }
  }
  g_originalStartGame(lobby, gameType, showPrompt);
  log::Info("[Chaos] Tipo de partida tras empezar: {}", GameFunction<GetGameTypeFn>(kGetGameTypeRva)());
}

}  // namespace

ChaosSquad::ChaosSquad(const memory::Module& exe, bool enabled) : exe_(exe) {
  g_exeBase = exe.base;
  g_enabled = enabled;
  log::Info("[Chaos] Modo Chaos Squad {}", enabled ? "ACTIVADO (chaos_squad = 1)" : "desactivado; solo observo");
}

void ChaosSquad::Tick() {
  if (finished_) {
    return;
  }
  const auto result = hook::HookFunction(exe_.base + kStartGameRva, kStartGameExpected,
                                         reinterpret_cast<const void*>(&StartGameDetour),
                                         reinterpret_cast<void**>(&g_originalStartGame));
  switch (result) {
    case hook::CallHookResult::NotReady:
      return;  // Lo intentamos otra vez en el siguiente Tick.
    case hook::CallHookResult::Installed:
      log::Info("[Chaos] Desvío de \"empezar partida\" instalado");
      break;
    case hook::CallHookResult::Failed:
      log::Error("[Chaos] No se pudo instalar el desvío de \"empezar partida\"");
      break;
  }
  finished_ = true;
}

}  // namespace so
