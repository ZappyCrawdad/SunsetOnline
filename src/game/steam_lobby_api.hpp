#pragma once

// Salas (lobbies), invitaciones y mensajes entre jugadores de Steam.
//
// Usamos la "API plana" de steam_api64.dll: funciones sueltas que reciben la
// interfaz como primer dato. El juego ya trae esa DLL y ya inició Steam, así que
// solo pedimos las interfaces que él no usa (salas y red).
//
// Un SteamID cabe en un uint64_t.

#include <cstdint>
#include <optional>
#include <string>

namespace so::steam::api {

// Prepara todo. false si Steam aún no está listo (se puede reintentar).
bool Init();
bool Ready();

// --- Llamadas que terminan más tarde (crear sala, entrar a una sala) ---------
using CallHandle = uint64_t;
enum class CallState { Pending, Done, Failed };
// Revisa una llamada; si terminó, copia el resultado (`size` bytes) en `result`.
CallState Poll(CallHandle call, void* result, int size, int callbackId);

// --- Salas --------------------------------------------------------------------
inline constexpr int kLobbyCreatedId = 513;  // Resultado de CreateLobby.
inline constexpr int kLobbyEnterId = 504;    // Resultado de JoinLobby.

// Resultados, con el mismo orden y tamaño que en Steam.
struct LobbyCreated {
  int32_t result;  // 1 = bien.
  uint64_t lobby;
};
struct LobbyEnter {
  uint64_t lobby;
  uint32_t permissions;
  bool locked;
  uint32_t response;  // 1 = bien.
};

CallHandle CreateFriendsLobby(int maxMembers);
CallHandle JoinLobby(uint64_t lobby);
void LeaveLobby(uint64_t lobby);
void SetMemberData(uint64_t lobby, const char* key, const std::string& value);
std::string MemberData(uint64_t lobby, uint64_t member, const char* key);
void SetLobbyData(uint64_t lobby, const char* key, const std::string& value);
int MemberCount(uint64_t lobby);
uint64_t MemberAt(uint64_t lobby, int index);
uint64_t LobbyOwner(uint64_t lobby);

// --- Amigos ---------------------------------------------------------------------
void OpenInviteDialog(uint64_t lobby);  // La ventana "Invitar a amigos" de la capa de Steam.
std::string FriendName(uint64_t user);
// "Invitar a jugar" y "Unirse a la partida" de la lista de amigos de Steam usan
// este texto: lo que un amigo recibe para entrar a la sala. Vacío = nadie puede.
void SetJoinText(const std::string& text);

// Avisos de Steam. Se llaman desde el hilo del juego (cuando él atiende a Steam).
using JoinRequestFn = void (*)(uint64_t lobby);     // Aceptaste una invitación o "Unirse a la partida".
using SessionRequestFn = void (*)(uint64_t user);   // Alguien quiere mandarnos mensajes.
void OnJoinRequest(JoinRequestFn fn);
void OnSessionRequest(SessionRequestFn fn);

// Si Steam abrió el juego desde una invitación, la sala viene en la línea de
// comandos ("+connect_lobby <número>").
std::optional<uint64_t> LobbyFromCommandLine();

// Saca el número de sala de un texto como "+connect_lobby 1234".
std::optional<uint64_t> LobbyFromText(const wchar_t* text);

// --- Mensajes directos entre jugadores (pasan por los servidores de Steam si hace falta)
bool Send(uint64_t to, const void* data, uint32_t size, bool reliable, int channel);
// Lee el siguiente mensaje del canal. false si no hay.
bool Receive(int channel, void* buffer, uint32_t capacity, uint32_t* size, uint64_t* from);
void AcceptSession(uint64_t user);
void CloseSession(uint64_t user);

}  // namespace so::steam::api
