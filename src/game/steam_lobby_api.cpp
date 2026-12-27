#include "game/steam_lobby_api.hpp"

#include "core/log.hpp"
#include "game/steam.hpp"

#include <windows.h>

#include <atomic>
#include <cwchar>
#include <string>

namespace so::steam::api {
namespace {

// Versiones de las interfaces que trae este juego (las mismas que pide Sunset.exe).
constexpr const char* kMatchmakingVersion = "SteamMatchMaking009";
constexpr const char* kNetworkingVersion = "SteamNetworking005";
constexpr const char* kUtilsVersion = "SteamUtils009";

constexpr int kFriendsOnlyLobby = 1;
constexpr int kSendUnreliable = 0;
constexpr int kSendReliable = 2;
constexpr int kGameLobbyJoinRequestedId = 333;
constexpr int kP2PSessionRequestId = 1202;
constexpr int kRichPresenceJoinRequestedId = 337;  // Invitación de la lista de amigos.
constexpr size_t kConnectTextSize = 256;

// Las funciones que usamos, con sus datos tal como los pide la DLL.
struct Flat {
  int32_t (*getUser)();
  int32_t (*getPipe)();
  void* (*genericInterface)(void* client, int32_t user, int32_t pipe, const char* version);
  void (*registerCallback)(void* callback, int id);

  uint64_t (*createLobby)(void*, int type, int max);
  uint64_t (*joinLobby)(void*, uint64_t);
  void (*leaveLobby)(void*, uint64_t);
  void (*setMemberData)(void*, uint64_t, const char*, const char*);
  const char* (*memberData)(void*, uint64_t, uint64_t, const char*);
  bool (*setLobbyData)(void*, uint64_t, const char*, const char*);
  int (*memberCount)(void*, uint64_t);
  uint64_t (*memberAt)(void*, uint64_t, int);
  uint64_t (*lobbyOwner)(void*, uint64_t);

  void (*inviteDialog)(void*, uint64_t);
  const char* (*friendName)(void*, uint64_t);
  bool (*setRichPresence)(void*, const char*, const char*);

  bool (*callCompleted)(void*, uint64_t, bool*);
  bool (*callResult)(void*, uint64_t, void*, int, int, bool*);

  bool (*send)(void*, uint64_t, const void*, uint32_t, int, int);
  bool (*available)(void*, uint32_t*, int);
  bool (*read)(void*, void*, uint32_t, uint32_t*, uint64_t*, int);
  bool (*accept)(void*, uint64_t);
  bool (*close)(void*, uint64_t);
};

Flat g_flat{};
void* g_matchmaking = nullptr;
void* g_networking = nullptr;
void* g_utils = nullptr;
void* g_friends = nullptr;
std::atomic<bool> g_ready{false};

std::atomic<JoinRequestFn> g_onJoinRequest{nullptr};
std::atomic<SessionRequestFn> g_onSessionRequest{nullptr};

// --- Avisos de Steam -----------------------------------------------------------
// Steam espera un objeto C++ con esta forma (CCallbackBase): tabla de funciones,
// banderas y número de aviso. Visual C++ pone primero la versión de Run con tres
// datos; las dos llaman a lo mismo.
struct Callback {
  void** functions;
  uint8_t flags;
  int32_t id;
  void (*handler)(const void* data);
  int32_t size;
};

void RunThree(Callback* self, const void* data, bool, uint64_t) { self->handler(data); }
void RunOne(Callback* self, const void* data) { self->handler(data); }
int SizeOf(Callback* self) { return self->size; }

void* g_callbackFunctions[] = {reinterpret_cast<void*>(&RunThree), reinterpret_cast<void*>(&RunOne),
                               reinterpret_cast<void*>(&SizeOf)};

void HandleJoinRequest(const void* data) {
  const uint64_t lobby = *static_cast<const uint64_t*>(data);  // GameLobbyJoinRequested_t: sala, amigo.
  log::Info("[Steam] Aceptaste unirte a una sala de Steam");
  if (const JoinRequestFn fn = g_onJoinRequest.load()) {
    fn(lobby);
  }
}

// GameRichPresenceJoinRequested_t: amigo (8 bytes) y el texto de conexión.
void HandlePresenceJoin(const void* data) {
  const char* text = static_cast<const char*>(data) + sizeof(uint64_t);
  std::wstring wide;
  for (size_t i = 0; i < kConnectTextSize && text[i] != 0; ++i) {
    wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(text[i])));
  }
  log::Info("[Steam] Aceptaste una invitación de la lista de amigos");
  const auto lobby = LobbyFromText(wide.c_str());
  if (const JoinRequestFn fn = g_onJoinRequest.load(); fn && lobby) {
    fn(*lobby);
  }
}

void HandleSessionRequest(const void* data) {
  const uint64_t user = *static_cast<const uint64_t*>(data);  // P2PSessionRequest_t: quién.
  if (const SessionRequestFn fn = g_onSessionRequest.load()) {
    fn(user);
  }
}

Callback g_joinCallback{g_callbackFunctions, 0, 0, &HandleJoinRequest, 16};
Callback g_sessionCallback{g_callbackFunctions, 0, 0, &HandleSessionRequest, 8};
Callback g_presenceCallback{g_callbackFunctions, 0, 0, &HandlePresenceJoin, static_cast<int32_t>(8 + kConnectTextSize)};

template <class Fn>
bool Load(HMODULE dll, const char* name, Fn& out) {
  out = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
  if (!out) {
    log::Warn("[Steam] steam_api64.dll no tiene {}", name);
  }
  return out != nullptr;
}

bool LoadAll(HMODULE dll) {
  bool ok = true;
  ok &= Load(dll, "SteamAPI_GetHSteamUser", g_flat.getUser);
  ok &= Load(dll, "SteamAPI_GetHSteamPipe", g_flat.getPipe);
  ok &= Load(dll, "SteamAPI_ISteamClient_GetISteamGenericInterface", g_flat.genericInterface);
  ok &= Load(dll, "SteamAPI_RegisterCallback", g_flat.registerCallback);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_CreateLobby", g_flat.createLobby);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_JoinLobby", g_flat.joinLobby);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_LeaveLobby", g_flat.leaveLobby);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_SetLobbyMemberData", g_flat.setMemberData);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_GetLobbyMemberData", g_flat.memberData);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_SetLobbyData", g_flat.setLobbyData);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers", g_flat.memberCount);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex", g_flat.memberAt);
  ok &= Load(dll, "SteamAPI_ISteamMatchmaking_GetLobbyOwner", g_flat.lobbyOwner);
  ok &= Load(dll, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog", g_flat.inviteDialog);
  ok &= Load(dll, "SteamAPI_ISteamFriends_GetFriendPersonaName", g_flat.friendName);
  ok &= Load(dll, "SteamAPI_ISteamFriends_SetRichPresence", g_flat.setRichPresence);
  ok &= Load(dll, "SteamAPI_ISteamUtils_IsAPICallCompleted", g_flat.callCompleted);
  ok &= Load(dll, "SteamAPI_ISteamUtils_GetAPICallResult", g_flat.callResult);
  ok &= Load(dll, "SteamAPI_ISteamNetworking_SendP2PPacket", g_flat.send);
  ok &= Load(dll, "SteamAPI_ISteamNetworking_IsP2PPacketAvailable", g_flat.available);
  ok &= Load(dll, "SteamAPI_ISteamNetworking_ReadP2PPacket", g_flat.read);
  ok &= Load(dll, "SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser", g_flat.accept);
  ok &= Load(dll, "SteamAPI_ISteamNetworking_CloseP2PSessionWithUser", g_flat.close);
  return ok;
}

}  // namespace

bool Init() {
  if (g_ready) {
    return true;
  }
  HMODULE dll = GetModuleHandleW(L"steam_api64.dll");
  void* client = steam::Client();
  g_friends = steam::Friends();
  if (!dll || !client || !g_friends) {
    return false;
  }
  if (!g_flat.getUser && !LoadAll(dll)) {
    return false;
  }
  const int32_t user = g_flat.getUser();
  const int32_t pipe = g_flat.getPipe();
  g_matchmaking = g_flat.genericInterface(client, user, pipe, kMatchmakingVersion);
  g_networking = g_flat.genericInterface(client, user, pipe, kNetworkingVersion);
  g_utils = g_flat.genericInterface(client, user, pipe, kUtilsVersion);
  if (!g_matchmaking || !g_networking || !g_utils) {
    log::Warn("[Steam] No pude abrir las interfaces de salas y red");
    return false;
  }
  g_flat.registerCallback(&g_joinCallback, kGameLobbyJoinRequestedId);
  g_flat.registerCallback(&g_sessionCallback, kP2PSessionRequestId);
  g_flat.registerCallback(&g_presenceCallback, kRichPresenceJoinRequestedId);
  g_ready = true;
  log::Info("[Steam] Salas e invitaciones de Steam listas");
  return true;
}

bool Ready() { return g_ready; }

CallState Poll(CallHandle call, void* result, int size, int callbackId) {
  bool failed = false;
  if (!g_flat.callCompleted(g_utils, call, &failed)) {
    return failed ? CallState::Failed : CallState::Pending;
  }
  if (!g_flat.callResult(g_utils, call, result, size, callbackId, &failed) || failed) {
    return CallState::Failed;
  }
  return CallState::Done;
}

CallHandle CreateFriendsLobby(int maxMembers) { return g_flat.createLobby(g_matchmaking, kFriendsOnlyLobby, maxMembers); }
CallHandle JoinLobby(uint64_t lobby) { return g_flat.joinLobby(g_matchmaking, lobby); }
void LeaveLobby(uint64_t lobby) { g_flat.leaveLobby(g_matchmaking, lobby); }

void SetMemberData(uint64_t lobby, const char* key, const std::string& value) {
  g_flat.setMemberData(g_matchmaking, lobby, key, value.c_str());
}

std::string MemberData(uint64_t lobby, uint64_t member, const char* key) {
  const char* value = g_flat.memberData(g_matchmaking, lobby, member, key);
  return value ? value : "";
}

void SetLobbyData(uint64_t lobby, const char* key, const std::string& value) {
  g_flat.setLobbyData(g_matchmaking, lobby, key, value.c_str());
}

int MemberCount(uint64_t lobby) { return g_flat.memberCount(g_matchmaking, lobby); }
uint64_t MemberAt(uint64_t lobby, int index) { return g_flat.memberAt(g_matchmaking, lobby, index); }
uint64_t LobbyOwner(uint64_t lobby) { return g_flat.lobbyOwner(g_matchmaking, lobby); }

void OpenInviteDialog(uint64_t lobby) { g_flat.inviteDialog(g_friends, lobby); }

std::string FriendName(uint64_t user) {
  const char* name = g_flat.friendName(g_friends, user);
  return name ? name : "";
}

void SetJoinText(const std::string& text) { g_flat.setRichPresence(g_friends, "connect", text.empty() ? nullptr : text.c_str()); }

void OnJoinRequest(JoinRequestFn fn) { g_onJoinRequest = fn; }
void OnSessionRequest(SessionRequestFn fn) { g_onSessionRequest = fn; }

std::optional<uint64_t> LobbyFromCommandLine() { return LobbyFromText(GetCommandLineW()); }

std::optional<uint64_t> LobbyFromText(const wchar_t* line) {
  const wchar_t* found = line ? std::wcsstr(line, L"+connect_lobby") : nullptr;
  if (!found) {
    return std::nullopt;
  }
  const uint64_t lobby = std::wcstoull(found + std::wcslen(L"+connect_lobby"), nullptr, 10);
  return lobby != 0 ? std::optional<uint64_t>(lobby) : std::nullopt;
}

bool Send(uint64_t to, const void* data, uint32_t size, bool reliable, int channel) {
  return g_flat.send(g_networking, to, data, size, reliable ? kSendReliable : kSendUnreliable, channel);
}

bool Receive(int channel, void* buffer, uint32_t capacity, uint32_t* size, uint64_t* from) {
  uint32_t waiting = 0;
  if (!g_flat.available(g_networking, &waiting, channel)) {
    return false;
  }
  return g_flat.read(g_networking, buffer, capacity, size, from, channel);
}

void AcceptSession(uint64_t user) { g_flat.accept(g_networking, user); }
void CloseSession(uint64_t user) { g_flat.close(g_networking, user); }

}  // namespace so::steam::api
