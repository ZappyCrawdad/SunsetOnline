#include "mod/player_identity.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/scaleform.hpp"
#include "game/steam.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <string>

namespace so::player_identity {
namespace {

using game::scaleform::CommandHash;
using game::scaleform::Value;

// AddLocalPlayer(gestor, usuario, ficha, tamaño): guarda la ficha que se manda
// al anfitrión al entrar en una partida.
constexpr uintptr_t kAddLocalPlayerRva = 0x12A8D00;
constexpr std::array<uint8_t, 10> kAddLocalPlayerExpected{
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
#pragma pack(push, 1)
struct OnlineId {
  uint8_t type;
  uint64_t value;
};
struct PlayerCard {
  char name[0x41];
  OnlineId id;
  uint8_t unknown[3];
};
#pragma pack(pop)
static_assert(offsetof(PlayerCard, id) == 0x41);
static_assert(sizeof(PlayerCard) == 0x4D);
constexpr uint8_t kSteamIdType = 1;

// Comandos de la pantalla de puntuación, y cómo busca ella a un jugador.
constexpr uintptr_t kScoreCommandRva = 0x4EF480;
constexpr std::array<uint8_t, 14> kScoreCommandExpected{
    0x48, 0x8B, 0xC4,                          // mov rax, rsp
    0x55,                                      // push rbp
    0x48, 0x8B, 0xEC,                          // mov rbp, rsp
    0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00,  // sub rsp, 0x80
};
constexpr uintptr_t kFindPlayerByNameRva = 0x4EF1B0;  // (pantalla, nombre) -> jugador
constexpr size_t kPlayerIdOffset = 0x89;              // jugador+0x89: OnlineId
constexpr uint32_t kViewProfile = CommandHash("viewProfile");
static_assert(kViewProfile == 0xF45ED3F1);  // Comprobado en Sunset.exe.

using AddLocalPlayerFn = bool (*)(void* manager, void* user, const void* card, uint32_t size);

uintptr_t g_exeBase = 0;
bool g_cardHooked = false;
bool g_scoreHooked = false;
AddLocalPlayerFn g_originalAddLocalPlayer = nullptr;
game::scaleform::ProcessCommandFn g_originalScoreCommand = nullptr;

// Copia un texto UTF-8 sin pasarse del tamaño y sin cortar una letra a la mitad
// (las letras con acento, por ejemplo, ocupan varios bytes).
template <size_t N>
void CopyUtf8(char (&target)[N], const std::string& text) {
  size_t length = std::min(text.size(), N - 1);
  while (length < text.size() && length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) {
    --length;
  }
  std::memset(target, 0, N);
  std::memcpy(target, text.data(), length);
}

bool AddLocalPlayerDetour(void* manager, void* user, const void* card, uint32_t size) {
  const std::string name = steam::PersonaName();
  const uint64_t id = steam::MyId();
  if (size != sizeof(PlayerCard) || !card || name.empty()) {
    log::Warn("[Jugador] Sin nombre de Steam (ficha de {} bytes); dejo el del juego", size);
    return g_originalAddLocalPlayer(manager, user, card, size);
  }
  PlayerCard mine;
  std::memcpy(&mine, card, sizeof(mine));
  CopyUtf8(mine.name, name);
  if (id != 0) {
    mine.id = {kSteamIdType, id};
  }
  log::Info("[Jugador] Entro en la partida con mi nombre de Steam{}", id != 0 ? " y mi perfil" : "");
  return g_originalAddLocalPlayer(manager, user, &mine, size);
}

void ViewProfile(void* screen, const char* name) {
  const auto findPlayer = reinterpret_cast<const uint8_t* (*)(void*, const char*)>(g_exeBase + kFindPlayerByNameRva);
  const uint8_t* player = findPlayer(screen, name);
  if (!player) {
    log::Warn("[Jugador] No encontré al jugador de la puntuación");
    return;
  }
  OnlineId id;
  std::memcpy(&id, player + kPlayerIdOffset, sizeof(id));
  if (id.type != kSteamIdType || id.value == 0) {
    log::Warn("[Jugador] Ese jugador no mandó su perfil de Steam (¿tiene una versión antigua del mod?)");
    return;
  }
  steam::OpenProfile(id.value);
}

void ScoreCommandDetour(void* screen, uint32_t command, const Value* args, uint32_t count) {
  if (command == kViewProfile && count > 0 && args && args[0].AsText()) {
    ViewProfile(screen, args[0].AsText());
    return;
  }
  g_originalScoreCommand(screen, command, args, count);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  steam::Init(exeBase);
}

void Tick() {
  if (!g_cardHooked) {
    g_cardHooked = hook::Install("Jugador", "ficha del jugador", g_exeBase + kAddLocalPlayerRva, kAddLocalPlayerExpected,
                                 &AddLocalPlayerDetour, &g_originalAddLocalPlayer);
  }
  if (!g_scoreHooked) {
    g_scoreHooked = hook::Install("Jugador", "ver perfil", g_exeBase + kScoreCommandRva, kScoreCommandExpected,
                                  &ScoreCommandDetour, &g_originalScoreCommand);
  }
}

}  // namespace so::player_identity
