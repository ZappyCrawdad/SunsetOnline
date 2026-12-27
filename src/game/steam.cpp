#include "game/steam.hpp"

#include "core/log.hpp"

#include <windows.h>
#include <shellapi.h>

namespace so::steam {
namespace {

// El juego pide sus "interfaces" de Steam así: ContextInit(&datos) devuelve una
// tabla de punteros. Hacemos la misma llamada, con sus mismos datos.
constexpr uintptr_t kContextDataRva = 0x30FF040;
constexpr uintptr_t kContextInitImportRva = 0x4980910;

struct Context {
  void* client;
  void* user;     // ISteamUser
  void* friends;  // ISteamFriends
};

// Posición de cada función en su interfaz. El juego usa GetSteamID y
// ActivateGameOverlayToUser en esas mismas posiciones; GetPersonaName es la
// primera de ISteamFriends en todas las versiones públicas de Steamworks.
constexpr size_t kUserGetSteamId = 2;
constexpr size_t kFriendsGetPersonaName = 0;
constexpr size_t kFriendsOverlayToUser = 0xE8 / sizeof(void*);

uintptr_t g_exeBase = 0;

Context* GetContext() {
  if (g_exeBase == 0) {
    return nullptr;
  }
  using ContextInitFn = Context* (*)(void*);
  const auto init = *reinterpret_cast<ContextInitFn*>(g_exeBase + kContextInitImportRva);
  return init ? init(reinterpret_cast<void*>(g_exeBase + kContextDataRva)) : nullptr;
}

template <class Fn>
Fn Method(void* object, size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[index]);
}

bool OverlayLoaded() { return GetModuleHandleW(L"GameOverlayRenderer64.dll") != nullptr; }

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

std::string PersonaName() {
  Context* context = GetContext();
  if (!context || !context->friends) {
    return {};
  }
  const char* name = Method<const char* (*)(void*)>(context->friends, kFriendsGetPersonaName)(context->friends);
  return name ? name : "";
}

uint64_t MyId() {
  Context* context = GetContext();
  if (!context || !context->user) {
    return 0;
  }
  uint64_t id = 0;
  Method<void* (*)(void*, uint64_t*)>(context->user, kUserGetSteamId)(context->user, &id);
  return id;
}

void* Client() {
  Context* context = GetContext();
  return context ? context->client : nullptr;
}

void* Friends() {
  Context* context = GetContext();
  return context ? context->friends : nullptr;
}

void OpenProfile(uint64_t steamId) {
  Context* context = GetContext();
  if (OverlayLoaded() && context && context->friends) {
    log::Info("[Steam] Abro el perfil en la capa de Steam");
    Method<void (*)(void*, const char*, uint64_t)>(context->friends, kFriendsOverlayToUser)(context->friends, "steamid", steamId);
    return;
  }
  log::Info("[Steam] La capa de Steam no está activa; abro el perfil en la ventana de Steam");
  const std::wstring url = L"steam://url/SteamIDPage/" + std::to_wstring(steamId);
  ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace so::steam
