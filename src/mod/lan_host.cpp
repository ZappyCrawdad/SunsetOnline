#include "mod/lan_host.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "game/lobby.hpp"
#include "game/net_info.hpp"
#include "mod/frame_events.hpp"
#include "mod/room_finder.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>

namespace so {
namespace {

using namespace game::net;

// El desvío es una función suelta (la llama el juego), así que lo que necesita
// saber lo guardamos aquí antes de instalarlo.
uintptr_t g_exeBase = 0;
// Lo que el juego pasó a "hospedar" al arrancar; JoinLate lo reutiliza luego.
void* g_gameNet = nullptr;
void* g_onResult = nullptr;
int g_hostCalls = 0;  // Cuántas veces quiso hospedar el juego.
bool g_joinRequested = false;  // El jugador (o JoinLate) pidió unirse desde la partida.
std::atomic<bool> g_rehostRequested{false};  // Cambió el papel de esta PC en el menú.

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool HostLanSession(void* gameNet, void* onResult) {
  if (!GameFunction<GameNetStartSessionFn>(kGameNetStartSessionRva)(gameNet, kSessionTypeLan)) {
    log::Warn("[LAN] No se pudo crear la sesión de red");
    return false;
  }
  void* session = Field<void*>(gameNet, kGameNetSessionOffset);

  alignas(16) std::array<uint8_t, kSessionRoomInfoSize> roomInfo{};
  GameFunction<SessionRoomInfoCtorFn>(kSessionRoomInfoCtorRva)(roomInfo.data());

  void** functions = Field<void**>(session, 0);
  const auto host = reinterpret_cast<SessionHostFn>(functions[kSessionHostSlot]);
  if (!host(session, roomInfo.data())) {
    log::Warn("[LAN] La sesión no aceptó hospedar");
    GameFunction<GameNetResetFn>(kGameNetResetRva)(gameNet);
    return false;
  }
  // Lo mismo que hace GameNetManager_Join al terminar. Cuando la sesión esté
  // lista, el juego avanza el modo y llama a onResult.
  Field<void*>(gameNet, kGameNetOnResultOffset) = onResult;
  Field<uint16_t>(gameNet, kGameNetModeOffset) = kGameNetModeNetworkStarting;
  log::Info("[LAN] Sesión de red creada (0x{:X}); esperando a que el juego termine de arrancarla",
            reinterpret_cast<uintptr_t>(session));
  return true;
}

// Si la búsqueda sigue en marcha, la esperamos un poco: el juego está en la
// pantalla de carga, así que una pausa corta no se nota.
std::optional<room_finder::Room> WaitForRoom() {
  using namespace std::chrono_literals;
  constexpr auto kMaxWait = 3s;
  const auto start = std::chrono::steady_clock::now();
  auto found = room_finder::FirstRoom();
  while (!found && !room_finder::Finished() && std::chrono::steady_clock::now() - start < kMaxWait) {
    Sleep(50);
    found = room_finder::FirstRoom();
  }
  return found;
}

bool JoinFoundRoom(void* gameNet, void* onResult) {
  const auto found = WaitForRoom();
  if (!found) {
    log::Warn("[LAN] La búsqueda no encontró ninguna partida (encontradas: {}, terminada: {})",
              room_finder::RoomsFound(), room_finder::Finished() ? "sí" : "no");
    return false;
  }
  // La sala debe seguir existiendo mientras el juego se conecta.
  alignas(16) static room_finder::Room room{};
  room = *found;
  // El anfitrión manda aquí un 2, pero la sesión LAN solo acepta 0 o 1.
  room[kRoomSessionTypeOffset] = kSessionTypeLan;
  const uint8_t* ip = room.data() + kRoomHostAddressOffset + kAddressIpOffset;
  log::Info("[LAN] Uniéndome a la partida de {}.{}.{}.{} (GameNetManager_Join)...", ip[0], ip[1], ip[2], ip[3]);
  if (!GameFunction<GameNetJoinFn>(kGameNetManagerJoinRva)(gameNet, room.data(), onResult)) {
    log::Warn("[LAN] GameNetManager_Join devolvió false");
    return false;
  }
  log::Info("[LAN] Conectando; el juego terminará de unirse por su cuenta");
  return true;
}

// Sustituye a GameNetManager_Host(gameNet, onResult).
bool HostDetour(void* gameNet, void* onResult) {
  g_gameNet = gameNet;
  g_onResult = onResult;
  ++g_hostCalls;
  if (JoinsFromGameplay(lan_role::Current()) && !g_joinRequested) {
    log::Info("[LAN] El juego quiere hospedar: dejo que cargue su mundo normal y me uno después");
    return GameFunction<GameNetHostFn>(kGameNetManagerHostRva)(gameNet, onResult);
  }
  if (JoinsFromGameplay(lan_role::Current())) {
    // Venimos de una partida (el intento de unirse desde ella devolvió el juego al
    // menú, o lo pidió direct_join). El mundo ya se preparó una vez, así que nos
    // unimos aquí, igual que el papel Join pero con todo inicializado.
    log::Info("[LAN] El juego quiere hospedar otra vez (vuelta {}): ahora me uno a la partida encontrada...",
              g_hostCalls);
    g_joinRequested = false;  // Un solo intento por petición.
    if (JoinFoundRoom(gameNet, onResult)) {
      return true;
    }
    log::Warn("[LAN] Sigo con la partida local normal, sin red");
    return GameFunction<GameNetHostFn>(kGameNetManagerHostRva)(gameNet, onResult);
  }
  if (lan_role::Current() == LanRole::Join) {
    log::Info("[LAN] El juego quiere hospedar: en su lugar me uno a la partida encontrada...");
    if (JoinFoundRoom(gameNet, onResult)) {
      return true;
    }
  } else {
    log::Info("[LAN] El juego quiere hospedar: creando una partida de red LAN...");
    if (HostLanSession(gameNet, onResult)) {
      return true;
    }
  }
  log::Warn("[LAN] Sigo con la partida local normal, sin red");
  return GameFunction<GameNetHostFn>(kGameNetManagerHostRva)(gameNet, onResult);
}

// Cierra la sesión de red y repite el paso del menú que la crea, para que
// HostDetour lo haga ya con el papel nuevo.
void RehostWhenReady() {
  void* lobby = reinterpret_cast<void*>(g_exeBase + game::lobby::kRva);
  const uint32_t netState = *reinterpret_cast<const uint32_t*>(g_exeBase + kGameNetStateRva);
  if (!g_rehostRequested || !game::lobby::IsWaiting(lobby) || netState != kGameNetStateInSession) {
    return;  // Si el menú o la red aún se preparan, esperamos.
  }
  g_rehostRequested = false;
  log::Info("[LAN] Preparo otra vez la partida del menú con el papel nuevo");
  GameFunction<void (*)()>(kGameNetLeaveRva)();
  game::lobby::State(lobby) = game::lobby::kStartNetwork;
}

}  // namespace

void RehostFromMenu() { g_rehostRequested = true; }
bool RehostPending() { return g_rehostRequested; }

void JoinFoundRoomFromMenu() {
  g_joinRequested = true;
  RehostFromMenu();
}

bool JoinFoundRoomFromGameplay() {
  if (!g_gameNet) {
    log::Warn("[LAN] Aún no conozco el gestor de red del juego; no puedo unirme");
    return false;
  }
  g_joinRequested = true;
  // En una partida local el gestor de red queda en modo 0x0004 ("local").
  // GameNetManager_Join solo acepta empezar desde modo 0 (sin red), así que
  // lo devolvemos a 0 si no hay ninguna sesión de red abierta.
  auto& mode = Field<uint16_t>(g_gameNet, kGameNetModeOffset);
  if (mode != 0 && Field<void*>(g_gameNet, kGameNetSessionOffset) == nullptr) {
    log::Info("[LAN] El gestor de red está en modo local (0x{:04X}); lo pongo en 0 para poder unirme", mode);
    mode = 0;
  }
  return JoinFoundRoom(g_gameNet, g_onResult);
}

LanHost::LanHost(const memory::Module& exe) : exe_(exe) {
  g_exeBase = exe.base;
  frame_events::Subscribe(&RehostWhenReady);
}

void LanHost::Tick() {
  if (finished_) {
    return;
  }
  const auto result = hook::RedirectCall(exe_.base + kHostGameCallSiteRva, exe_.base + kGameNetManagerHostRva,
                                         reinterpret_cast<const void*>(&HostDetour));
  switch (result) {
    case hook::CallHookResult::NotReady:
      return;  // Lo intentamos otra vez en el siguiente Tick.
    case hook::CallHookResult::Installed:
      log::Info("[LAN] Desvío de \"hospedar\" instalado");
      break;
    case hook::CallHookResult::Failed:
      log::Error("[LAN] No se pudo instalar el desvío de \"hospedar\"");
      break;
  }
  finished_ = true;
}

}  // namespace so
