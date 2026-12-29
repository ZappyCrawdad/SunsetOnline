#pragma once

// Lo que sabemos del sistema de red de Sunset.exe (ver symbols.csv).
//
// Resumen: Net_Init copia una configuración de red a g_netConfig. Si la red
// está activada arranca Winsock, apunta la IP local y, si además está activado
// el modo LAN, crea el buscador de partidas LAN (g_roomListLan), que usa el
// grupo multicast 226.0.0.1.

#include <cstddef>
#include <cstdint>

namespace so::game::net {

// g_netConfig: 0x20 bytes que nos interesan.
inline constexpr uintptr_t kConfigRva = 0x4336330;
inline constexpr size_t kConfigSize = 0x20;

inline constexpr size_t kEnabledOffset = 0x10;         // byte: 1 = el juego usa la red.
inline constexpr size_t kLanOffset = 0x12;             // byte: 1 = crear el buscador LAN.
inline constexpr size_t kLocalIpOffset = 0x18;         // 4 bytes: IP local (192.168.x.x).
inline constexpr size_t kInitializedOffset = 0x1C;     // byte: 1 = Net_Init terminó bien.
inline constexpr size_t kWinsockStartedOffset = 0x1D;  // byte: 1 = WSAStartup hecho.

// Puntero al buscador de partidas LAN (objeto de 0x1250 bytes). 0 = no existe.
inline constexpr uintptr_t kRoomListLanRva = 0x4336818;
inline constexpr size_t kRoomListSearchStateOffset = 0x1220;  // dword: != 0 mientras busca.
inline constexpr size_t kRoomListHostCountOffset = 0x1238;    // dword: partidas propias que anuncia.

// --- GameNet: la capa del juego que hospeda o se une a partidas --------------
// Así lo usa el emparejamiento de Chaos Squad (CrossGameSystem): busca salas;
// si encuentra una llama a GameNet_JoinGame(sala) y, si no, a GameNet_HostGame().
inline constexpr uintptr_t kGameNetRva = 0x3C46358;       // Puntero al objeto GameNet.
inline constexpr uintptr_t kGameNetStateRva = 0x3C46360;  // dword: 0 = libre, 1 = arrancando, 9 = en sesión.
inline constexpr uint32_t kGameNetStateInSession = 9;

// Campos del objeto GameNetManager (al que apunta g_gameNet).
inline constexpr size_t kGameNetSessionOffset = 0x08;  // Puntero a la sesión de red. De fábrica solo la crea "unirse".
inline constexpr size_t kGameNetOnResultOffset = 0x10;  // Función a la que avisar cuando termine de arrancar.
// word. Byte bajo: 0 = libre, 1 = arrancando, 2 = listo, 3 = falló, 4 = en marcha, 5 = cerrándose.
// Byte alto: 1 = con sesión de red, 0 = solo local.
inline constexpr size_t kGameNetModeOffset = 0x3C;
inline constexpr uint16_t kGameNetModeNetworkStarting = 0x0101;

// Campos de una sesión de red (objeto de 0x5B70 bytes).
inline constexpr size_t kSessionPeerCountOffset = 0x5688;  // dword: conexiones con otros jugadores.
inline constexpr size_t kSessionFlagsOffset = 0x5A8C;      // dword: 0x1 = creada, 0x2 = hospeda (y se anuncia), 0x4 = arrancando.
inline constexpr size_t kSessionHostSlot = 0xB0 / 8;       // Función virtual Session::Host(info).

// Descripción de la partida que recibe Session::Host. Su constructor pone los valores por defecto.
inline constexpr uintptr_t kSessionRoomInfoCtorRva = 0x18F3EB0;
inline constexpr size_t kSessionRoomInfoSize = 0xB4;

// Sesiones que el buscador LAN anuncia a quien pregunta (2 punteros).
inline constexpr size_t kRoomListSessionsOffset = 0x1228;
inline constexpr uintptr_t kHostGameCallSiteRva = 0x552B7B;    // GameNet_HostGame: "call GameNetManager_Host".
inline constexpr uintptr_t kGameNetManagerHostRva = 0x12A5970;  // Prepara una partida solo local, sin sesión de red.
inline constexpr uintptr_t kGameNetResetRva = 0x12A5AD0;        // Destruye la sesión y deja el GameNet a cero.
inline constexpr uintptr_t kGameNetLeaveRva = 0x552170;         // GameNet_Leave(): cierra la sesión de esta PC y vacía la lista de jugadores.
inline constexpr uintptr_t kGameNetJoinGameRva = 0x552120;
inline constexpr uintptr_t kGameNetManagerJoinRva = 0x12A58F0;  // (gameNet, sala, onResult): crea la sesión y se conecta.

// Cifrado de los mensajes de red. Se elige con "-cryptography none|partial|simple|tcp_only|udp_only|full"
// (por defecto full = 5, AES-GCM con una clave que daba el servicio en línea).
inline constexpr uintptr_t kNetCryptoModeRva = 0x37A38FC;  // g_netCryptoMode: 0 = none ... 5 = full.

// Dentro de la función que manda el estado de las misiones a quien se une:
// el salto "si no hay misiones activas" del mensaje MissionStateActiveMissionStoreSync.
inline constexpr uintptr_t kActiveMissionSyncSkipRva = 0x12456E8;

// GameNetManager_StartSession(gameNet, tipo): crea la sesión de red con los
// jugadores locales y la registra en el buscador LAN. El juego solo la llama al
// "unirse" (con tipo = byte +0xB0 de la sala, 1 = LAN). Exige modo = 0.
inline constexpr uintptr_t kGameNetStartSessionRva = 0x12A5D50;
inline constexpr uint32_t kSessionTypeLan = 1;  // SessionManager_CreateSession rechaza tipos mayores que 1.

using GameNetStartSessionFn = bool (*)(void* gameNet, uint32_t type);
using GameNetHostFn = bool (*)(void* gameNet, void* onResult);
using GameNetResetFn = void (*)(void* gameNet);
using SessionRoomInfoCtorFn = void* (*)(void* info);
using SessionHostFn = bool (*)(void* session, const void* info);
using GameNetJoinGameFn = bool (*)(const void* room);
using GameNetJoinFn = bool (*)(void* gameNet, const void* room, void* onResult);

// --- Buscar partidas -------------------------------------------------------
// Así lo hace la pantalla GUI::FindGameUI del juego:
//   RoomListParams params;           // constructor
//   params.timeout = 200;            // +0xC0
//   params.localPlayers = 1;         // +0x14E
//   RoomListParams_Set(&params, 0);
//   params.lan = true;               // +0xB0
//   RoomList_Start(&params, callback, contexto);
// El juego llama a callback(sala, ?, contexto) por cada partida encontrada y
// una última vez con sala = nullptr cuando termina.

inline constexpr uintptr_t kRoomListParamsCtorRva = 0x18F4110;
inline constexpr uintptr_t kRoomListParamsSetRva = 0x18F40E0;
inline constexpr uintptr_t kRoomListStartRva = 0x18F4190;

inline constexpr size_t kParamsSize = 0x158;  // Medido: el último campo es +0x154 (4 bytes).
inline constexpr size_t kParamsTimeoutOffset = 0xC0;
inline constexpr size_t kParamsLanOffset = 0xB0;
inline constexpr size_t kParamsUnknownB1Offset = 0xB1;  // FindGameUI lo pone a 0.
inline constexpr size_t kParamsLocalPlayersOffset = 0x14E;
inline constexpr size_t kRoomInfoSize = 0xF8;  // Bytes de cada partida que llega al callback.
// Sala = info de 0xB4 bytes (la que manda el anfitrión) + dirección del anfitrión.
inline constexpr size_t kRoomSessionTypeOffset = 0xB0;  // Join se lo pasa a StartSession como tipo.
inline constexpr size_t kRoomHostAddressOffset = 0xB4;
inline constexpr size_t kAddressIpOffset = 0x08;        // 4 bytes, p. ej. C0 A8 64 0F = 192.168.100.15.

using RoomListParamsCtorFn = void* (*)(void* params);
using RoomListParamsSetFn = void (*)(void* params, int32_t value);
using RoomListCallbackFn = void (*)(const void* room, uintptr_t unknown, void* context);
using RoomListStartFn = bool (*)(void* params, RoomListCallbackFn callback, void* context);

}  // namespace so::game::net
