// Muchos sockets a la vez en select(): el valor de fábrica de Windows es 64.
#define FD_SETSIZE 256
#include <winsock2.h>
#include <ws2tcpip.h>

#include "mod/steam_tunnel.hpp"

#include "core/import_hook.hpp"
#include "core/log.hpp"
#include "core/winsock_spy.hpp"
#include "game/steam_lobby_api.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace so::steam_tunnel {
namespace {

using namespace std::chrono_literals;
namespace api = steam::api;

// --- Mensajes del túnel ---------------------------------------------------------
enum class Kind : uint8_t { Udp = 1, Open = 2, Data = 3, Close = 4, Hello = 5, Mod = 6 };
constexpr uint8_t kFromOpener = 1;  // Bandera: lo manda quien abrió la conexión TCP.

#pragma pack(push, 1)
struct Header {
  Kind kind;
  uint8_t flags;
  uint16_t srcPort;  // Puerto del juego en quien manda.
  uint16_t dstPort;  // Puerto del juego en quien recibe.
  uint32_t stream;   // Número de la conexión TCP.
};
#pragma pack(pop)

constexpr int kUdpChannel = 0;
constexpr int kTcpChannel = 1;  // Seguro y en orden.
constexpr uint32_t kMaxUnreliable = 1100;  // Steam no manda sin garantía mensajes más grandes.
constexpr size_t kChunk = 16 * 1024;
constexpr uint16_t kDiscoveryPort = 59003;  // La búsqueda de partidas LAN del juego.

struct PeerInfo {
  uint64_t id;
  uint32_t realIp;
  uint32_t fakeIp;
};

struct StreamKey {
  uint64_t peer;
  uint32_t id;
  bool iOpened;
  auto operator<=>(const StreamKey&) const = default;
};

struct PendingConnect {
  SOCKET listener;
  uint64_t peer;
  uint16_t dstPort;
  SOCKET game;
  uint32_t id;
};

// --- Estado (lo protege g_mutex) -------------------------------------------------
std::mutex g_mutex;
std::atomic<bool> g_active{false};
uint64_t g_me = 0;
uint32_t g_myReal = 0;
uint32_t g_myFake = 0;
std::vector<PeerInfo> g_peers;
std::map<std::pair<uint64_t, uint16_t>, SOCKET> g_udpRelays;  // (jugador, su puerto) -> socket nuestro.
std::map<uint16_t, sockaddr_in> g_relayPortToFake;            // Nuestro puerto -> de dónde dice venir.
std::vector<PendingConnect> g_pending;
std::map<StreamKey, SOCKET> g_streams;
std::map<uint16_t, sockaddr_in> g_acceptPortToFake;  // Puerto de nuestra conexión -> quién la abrió.
std::map<SOCKET, sockaddr_in> g_peerNames;           // Socket del juego -> con quién cree hablar.
uint32_t g_nextStream = 1;
std::array<std::atomic<MessageFn>, 256> g_listeners{};

// --- Funciones originales -----------------------------------------------------------
using SendToFn = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
using RecvFromFn = int(WSAAPI*)(SOCKET, char*, int, int, sockaddr*, int*);
using ConnectFn = int(WSAAPI*)(SOCKET, const sockaddr*, int);
using AcceptFn = SOCKET(WSAAPI*)(SOCKET, sockaddr*, int*);
using PeerNameFn = int(WSAAPI*)(SOCKET, sockaddr*, int*);

SendToFn g_nextSendTo = nullptr;
RecvFromFn g_nextRecvFrom = nullptr;
ConnectFn g_nextConnect = nullptr;
AcceptFn g_nextAccept = nullptr;
PeerNameFn g_nextPeerName = nullptr;

// --- Ayudas -----------------------------------------------------------------------
uint32_t FakeIpFor(uint64_t steamId) {
  const auto account = static_cast<uint32_t>(steamId);
  uint8_t low = static_cast<uint8_t>(account);
  if (low == 0 || low == 255) {
    low = 1;
  }
  const std::array<uint8_t, 4> bytes{10, 77, static_cast<uint8_t>(account >> 8), low};
  uint32_t ip = 0;
  std::memcpy(&ip, bytes.data(), 4);
  return ip;
}

std::string IpText(uint32_t ip) {
  const auto* b = reinterpret_cast<const uint8_t*>(&ip);
  return std::format("{}.{}.{}.{}", b[0], b[1], b[2], b[3]);
}

sockaddr_in Address(uint32_t ip, uint16_t port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = ip;
  a.sin_port = htons(port);
  return a;
}

uint32_t Loopback() { return htonl(INADDR_LOOPBACK); }

bool IsMulticast(uint32_t ip) { return (ntohl(ip) & 0xF0000000u) == 0xE0000000u; }

uint16_t LocalPort(SOCKET s) {
  sockaddr_in a{};
  int len = sizeof(a);
  return getsockname(s, reinterpret_cast<sockaddr*>(&a), &len) == 0 ? ntohs(a.sin_port) : 0;
}

// Dos casas distintas pueden tener la misma IP local (casi todas usan 192.168.1.x), así
// que la IP del túnel manda sobre la real, y la nuestra nunca es la de otro.
const PeerInfo* PeerByIp(uint32_t ip) {
  const auto byFake = std::ranges::find(g_peers, ip, &PeerInfo::fakeIp);
  if (byFake != g_peers.end()) {
    return &*byFake;
  }
  const auto byReal = std::ranges::find(g_peers, ip, &PeerInfo::realIp);
  return ip != 0 && ip != g_myReal && byReal != g_peers.end() ? &*byReal : nullptr;
}

const PeerInfo* PeerById(uint64_t id) {
  for (const PeerInfo& p : g_peers) {
    if (p.id == id) {
      return &p;
    }
  }
  return nullptr;
}

// Algunos mensajes del juego llevan IPs dentro (por ejemplo, la descripción de
// la partida). Las cambiamos para que cada PC vea las mismas IPs que el túnel.
int RewriteIps(uint8_t* data, size_t size, uint32_t from, uint32_t to) {
  if (from == 0 || from == to || size < 4) {
    return 0;
  }
  int changed = 0;
  for (size_t i = 0; i + 4 <= size; ++i) {
    if (std::memcmp(data + i, &from, 4) == 0) {
      std::memcpy(data + i, &to, 4);
      ++changed;
      i += 3;
    }
  }
  return changed;
}

// Solo hace falta en la búsqueda de partidas: la respuesta trae la IP del
// anfitrión. En lo demás no tocamos nada (si el juego usa la IP real de otro
// jugador, el túnel también la reconoce).
void RewriteDiscovery(uint8_t* data, size_t size, const PeerInfo& peer) {
  static int logged = 0;
  const int theirs = RewriteIps(data, size, peer.realIp, peer.fakeIp);
  const int mine = RewriteIps(data, size, g_myFake, g_myReal);
  if ((theirs > 0 || mine > 0) && logged < 10) {
    ++logged;
    log::Info("[Túnel] Búsqueda de partidas: cambié {} IP de {} y {} mía en un mensaje de {} bytes", theirs,
              IpText(peer.realIp), mine, size);
  }
}

// Que el sistema no junte mensajes pequeños para mandarlos después.
void SendRightAway(SOCKET s) {
  const BOOL on = TRUE;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on));
}

bool SendFrame(uint64_t to, Header header, const void* payload, size_t size, bool reliable, int channel) {
  std::vector<uint8_t> frame(sizeof(Header) + size);
  std::memcpy(frame.data(), &header, sizeof(Header));
  if (size > 0) {
    std::memcpy(frame.data() + sizeof(Header), payload, size);
  }
  return api::Send(to, frame.data(), static_cast<uint32_t>(frame.size()), reliable, channel);
}

// --- Ganchos (hilo del juego) ---------------------------------------------------------
int WSAAPI SendToHook(SOCKET s, const char* buffer, int length, int flags, const sockaddr* to, int toLength) {
  if (g_active && to && toLength >= static_cast<int>(sizeof(sockaddr_in)) && to->sa_family == AF_INET && length >= 0) {
    const auto* in = reinterpret_cast<const sockaddr_in*>(to);
    const uint16_t port = ntohs(in->sin_port);
    std::vector<uint64_t> targets;
    {
      std::lock_guard lock(g_mutex);
      if (IsMulticast(in->sin_addr.s_addr) && port == kDiscoveryPort) {
        for (const PeerInfo& p : g_peers) {
          targets.push_back(p.id);
        }
      } else if (const PeerInfo* p = PeerByIp(in->sin_addr.s_addr)) {
        targets.push_back(p->id);
      }
    }
    if (!targets.empty()) {
      const Header header{Kind::Udp, 0, LocalPort(s), port, 0};
      const bool reliable = static_cast<uint32_t>(length) + sizeof(Header) > kMaxUnreliable;
      for (const uint64_t id : targets) {
        SendFrame(id, header, buffer, static_cast<size_t>(length), reliable, kUdpChannel);
      }
      return length;
    }
  }
  return g_nextSendTo(s, buffer, length, flags, to, toLength);
}

int WSAAPI RecvFromHook(SOCKET s, char* buffer, int length, int flags, sockaddr* from, int* fromLength) {
  const int result = g_nextRecvFrom(s, buffer, length, flags, from, fromLength);
  if (result > 0 && from && fromLength && *fromLength >= static_cast<int>(sizeof(sockaddr_in)) &&
      from->sa_family == AF_INET) {
    auto* in = reinterpret_cast<sockaddr_in*>(from);
    if (in->sin_addr.s_addr == Loopback()) {
      std::lock_guard lock(g_mutex);
      if (const auto it = g_relayPortToFake.find(ntohs(in->sin_port)); it != g_relayPortToFake.end()) {
        *in = it->second;
      }
    }
  }
  return result;
}

int WSAAPI ConnectHook(SOCKET s, const sockaddr* name, int length) {
  if (g_active && name && length >= static_cast<int>(sizeof(sockaddr_in)) && name->sa_family == AF_INET) {
    const auto* in = reinterpret_cast<const sockaddr_in*>(name);
    std::unique_lock lock(g_mutex);
    if (const PeerInfo* peer = PeerByIp(in->sin_addr.s_addr)) {
      // Un "enchufe" nuestro en 127.0.0.1: el juego se conecta a él y nosotros
      // pasamos todo por Steam.
      SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
      sockaddr_in local = Address(Loopback(), 0);
      int localLength = sizeof(local);
      if (listener != INVALID_SOCKET && bind(listener, reinterpret_cast<sockaddr*>(&local), sizeof(local)) == 0 &&
          listen(listener, 1) == 0 &&
          getsockname(listener, reinterpret_cast<sockaddr*>(&local), &localLength) == 0) {
        const uint16_t dstPort = ntohs(in->sin_port);
        const uint32_t id = g_nextStream++;
        g_pending.push_back({listener, peer->id, dstPort, s, id});
        g_peerNames[s] = Address(peer->fakeIp, dstPort);
        log::Info("[Túnel] El juego se conecta (TCP) a {}:{}; lo paso por Steam (conexión {})", IpText(peer->fakeIp),
                  dstPort, id);
        lock.unlock();
        return g_nextConnect(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
      }
      if (listener != INVALID_SOCKET) {
        closesocket(listener);
      }
      log::Warn("[Túnel] No pude preparar la conexión local; el juego la intentará directo");
    }
  }
  return g_nextConnect(s, name, length);
}

SOCKET WSAAPI AcceptHook(SOCKET s, sockaddr* address, int* length) {
  const SOCKET result = g_nextAccept(s, address, length);
  if (result == INVALID_SOCKET || !g_active) {
    return result;
  }
  sockaddr_in real{};
  int realLength = sizeof(real);
  if (getpeername(result, reinterpret_cast<sockaddr*>(&real), &realLength) != 0 || real.sin_family != AF_INET ||
      real.sin_addr.s_addr != Loopback()) {
    return result;
  }
  std::lock_guard lock(g_mutex);
  const auto it = g_acceptPortToFake.find(ntohs(real.sin_port));
  if (it == g_acceptPortToFake.end()) {
    return result;
  }
  g_peerNames[result] = it->second;
  if (address && length && *length >= static_cast<int>(sizeof(sockaddr_in))) {
    *reinterpret_cast<sockaddr_in*>(address) = it->second;
    *length = sizeof(sockaddr_in);
  }
  return result;
}

int WSAAPI PeerNameHook(SOCKET s, sockaddr* address, int* length) {
  if (g_active && address && length && *length >= static_cast<int>(sizeof(sockaddr_in))) {
    std::lock_guard lock(g_mutex);
    if (const auto it = g_peerNames.find(s); it != g_peerNames.end()) {
      *reinterpret_cast<sockaddr_in*>(address) = it->second;
      *length = sizeof(sockaddr_in);
      return 0;
    }
  }
  return g_nextPeerName(s, address, length);
}

// --- Hilo del túnel -------------------------------------------------------------------
SOCKET UdpRelay(uint64_t peer, uint16_t srcPort, uint32_t fakeIp) {
  const auto key = std::make_pair(peer, srcPort);
  if (const auto it = g_udpRelays.find(key); it != g_udpRelays.end()) {
    return it->second;
  }
  SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in local = Address(Loopback(), 0);
  if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
    if (s != INVALID_SOCKET) {
      closesocket(s);
    }
    return INVALID_SOCKET;
  }
  g_udpRelays[key] = s;
  g_relayPortToFake[LocalPort(s)] = Address(fakeIp, srcPort);
  return s;
}

void CloseStream(const StreamKey& key) {
  if (const auto it = g_streams.find(key); it != g_streams.end()) {
    closesocket(it->second);
    g_streams.erase(it);
  }
}

void OpenRemoteStream(const PeerInfo& peer, const Header& h) {
  const StreamKey key{peer.id, h.stream, false};
  SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  const sockaddr_in target = Address(Loopback(), h.dstPort);
  if (s == INVALID_SOCKET || connect(s, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) != 0) {
    log::Warn("[Túnel] El juego no aceptó la conexión {} en el puerto {}", h.stream, h.dstPort);
    if (s != INVALID_SOCKET) {
      closesocket(s);
    }
    const Header close{Kind::Close, 0, 0, 0, h.stream};
    SendFrame(peer.id, close, nullptr, 0, true, kTcpChannel);
    return;
  }
  SendRightAway(s);
  g_acceptPortToFake[LocalPort(s)] = Address(peer.fakeIp, h.srcPort);
  g_streams[key] = s;
  log::Info("[Túnel] {} abrió la conexión {} hacia mi puerto {}", IpText(peer.fakeIp), h.stream, h.dstPort);
}

void HandleFrame(uint64_t from, uint8_t* data, uint32_t size) {
  if (size < sizeof(Header)) {
    return;
  }
  Header h{};
  std::memcpy(&h, data, sizeof(Header));
  uint8_t* payload = data + sizeof(Header);
  const size_t payloadSize = size - sizeof(Header);

  std::lock_guard lock(g_mutex);
  const PeerInfo* peer = PeerById(from);
  if (!peer) {
    return;
  }
  switch (h.kind) {
    case Kind::Udp: {
      const SOCKET relay = UdpRelay(peer->id, h.srcPort, peer->fakeIp);
      if (relay == INVALID_SOCKET) {
        return;
      }
      if (h.srcPort == kDiscoveryPort || h.dstPort == kDiscoveryPort) {
        RewriteDiscovery(payload, payloadSize, *peer);
      }
      const sockaddr_in target = Address(Loopback(), h.dstPort);
      sendto(relay, reinterpret_cast<const char*>(payload), static_cast<int>(payloadSize), 0,
             reinterpret_cast<const sockaddr*>(&target), sizeof(target));
      return;
    }
    case Kind::Open:
      OpenRemoteStream(*peer, h);
      return;
    case Kind::Data: {
      // Si lo manda quien abrió, del lado de aquí la conexión la abrió él.
      const StreamKey key{peer->id, h.stream, (h.flags & kFromOpener) == 0};
      const auto it = g_streams.find(key);
      if (it == g_streams.end()) {
        return;
      }
      size_t sent = 0;
      while (sent < payloadSize) {
        const int n = send(it->second, reinterpret_cast<const char*>(payload + sent),
                           static_cast<int>(payloadSize - sent), 0);
        if (n <= 0) {
          CloseStream(key);
          return;
        }
        sent += static_cast<size_t>(n);
      }
      return;
    }
    case Kind::Close:
      CloseStream({peer->id, h.stream, (h.flags & kFromOpener) == 0});
      return;
    case Kind::Hello:
      return;
    case Kind::Mod:
      if (const MessageFn fn = g_listeners[h.flags].load()) {
        fn(peer->id, payload, payloadSize);
      }
      return;
  }
}

void ServeSockets() {
  fd_set readable;
  FD_ZERO(&readable);
  {
    std::lock_guard lock(g_mutex);
    for (const PendingConnect& p : g_pending) {
      FD_SET(p.listener, &readable);
    }
    for (const auto& [key, s] : g_streams) {
      if (readable.fd_count < FD_SETSIZE) {
        FD_SET(s, &readable);
      }
    }
  }
  if (readable.fd_count == 0) {
    std::this_thread::sleep_for(2ms);
    return;
  }
  timeval wait{0, 2000};
  if (select(0, &readable, nullptr, nullptr, &wait) <= 0) {
    return;
  }
  std::vector<std::pair<uint64_t, std::vector<uint8_t>>> outgoing;  // Se manda fuera del candado.
  {
    std::lock_guard lock(g_mutex);
    for (auto it = g_pending.begin(); it != g_pending.end();) {
      if (!FD_ISSET(it->listener, &readable)) {
        ++it;
        continue;
      }
      const SOCKET accepted = accept(it->listener, nullptr, nullptr);
      closesocket(it->listener);
      if (accepted != INVALID_SOCKET) {
        SendRightAway(accepted);
        g_streams[{it->peer, it->id, true}] = accepted;
        const Header h{Kind::Open, kFromOpener, LocalPort(it->game), it->dstPort, it->id};
        std::vector<uint8_t> frame(sizeof(Header));
        std::memcpy(frame.data(), &h, sizeof(Header));
        outgoing.emplace_back(it->peer, std::move(frame));
      }
      it = g_pending.erase(it);
    }
    static std::array<uint8_t, kChunk> buffer;
    for (auto it = g_streams.begin(); it != g_streams.end();) {
      if (!FD_ISSET(it->second, &readable)) {
        ++it;
        continue;
      }
      const int n = recv(it->second, reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
      const uint8_t flags = it->first.iOpened ? kFromOpener : 0;
      if (n > 0) {
        const Header h{Kind::Data, flags, 0, 0, it->first.id};
        std::vector<uint8_t> frame(sizeof(Header) + static_cast<size_t>(n));
        std::memcpy(frame.data(), &h, sizeof(Header));
        std::memcpy(frame.data() + sizeof(Header), buffer.data(), static_cast<size_t>(n));
        outgoing.emplace_back(it->first.peer, std::move(frame));
        ++it;
      } else {
        const Header h{Kind::Close, flags, 0, 0, it->first.id};
        std::vector<uint8_t> frame(sizeof(Header));
        std::memcpy(frame.data(), &h, sizeof(Header));
        outgoing.emplace_back(it->first.peer, std::move(frame));
        closesocket(it->second);
        it = g_streams.erase(it);
      }
    }
  }
  for (auto& [to, frame] : outgoing) {
    api::Send(to, frame.data(), static_cast<uint32_t>(frame.size()), true, kTcpChannel);
  }
}

void SayHello() {
  std::vector<uint64_t> peers;
  {
    std::lock_guard lock(g_mutex);
    for (const PeerInfo& p : g_peers) {
      peers.push_back(p.id);
    }
  }
  const Header h{Kind::Hello, 0, 0, 0, 0};
  for (const uint64_t id : peers) {
    SendFrame(id, h, nullptr, 0, false, kUdpChannel);
  }
}

void TunnelThread() {
  static std::array<uint8_t, 64 * 1024 + sizeof(Header)> buffer;
  auto lastHello = std::chrono::steady_clock::now();
  for (;;) {
    if (!g_active) {
      std::this_thread::sleep_for(50ms);
      continue;
    }
    for (const int channel : {kUdpChannel, kTcpChannel}) {
      uint32_t size = 0;
      uint64_t from = 0;
      while (api::Receive(channel, buffer.data(), static_cast<uint32_t>(buffer.size()), &size, &from)) {
        HandleFrame(from, buffer.data(), size);
      }
    }
    ServeSockets();
    if (const auto now = std::chrono::steady_clock::now(); now - lastHello > 2s) {
      lastHello = now;
      SayHello();
    }
  }
}

// Nos ponemos delante: si el espía de red ya enganchó la función, nos metemos
// entre él y Windows; si no, enganchamos el exe directamente.
template <class Fn>
bool Attach(const memory::Module& exe, const char* name, Fn& next, Fn mine) {
  if (next) {
    return true;
  }
  if (void* previous = winsock_spy::SwapNext(name, reinterpret_cast<void*>(mine))) {
    next = reinterpret_cast<Fn>(previous);
    return true;
  }
  HMODULE ws2 = GetModuleHandleW(L"ws2_32.dll");
  const auto original = ws2 ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(ws2, name))) : nullptr;
  if (!original) {
    return false;
  }
  next = original;  // Antes de redirigir: el juego puede llamar en ese mismo momento.
  if (hook::RedirectImport(exe, reinterpret_cast<const void*>(original), reinterpret_cast<const void*>(mine)) > 0) {
    return true;
  }
  next = nullptr;
  return false;
}

}  // namespace

bool Install(const memory::Module& exe) {
  static bool started = false;
  const bool ok = Attach(exe, "sendto", g_nextSendTo, &SendToHook) &
                  Attach(exe, "recvfrom", g_nextRecvFrom, &RecvFromHook) &
                  Attach(exe, "connect", g_nextConnect, &ConnectHook) & Attach(exe, "accept", g_nextAccept, &AcceptHook);
  if (!ok) {
    return false;
  }
  Attach(exe, "getpeername", g_nextPeerName, &PeerNameHook);  // El juego quizá no la usa.
  if (!g_nextPeerName) {
    g_nextPeerName = &getpeername;
  }
  if (!started) {
    started = true;
    std::thread(&TunnelThread).detach();
    log::Info("[Túnel] Listo para pasar la red del juego por Steam");
  }
  return true;
}

void SetPeers(uint64_t mySteamId, uint32_t myRealIp, const std::vector<Peer>& peers) {
  std::lock_guard lock(g_mutex);
  g_me = mySteamId;
  g_myReal = myRealIp;
  g_myFake = FakeIpFor(mySteamId);
  std::vector<PeerInfo> next;
  for (const Peer& p : peers) {
    next.push_back({p.steamId, p.realIp, FakeIpFor(p.steamId)});
  }
  // Quien ya no está: cerramos sus conexiones.
  for (const PeerInfo& old : g_peers) {
    bool stays = false;
    for (const PeerInfo& p : next) {
      stays |= p.id == old.id;
    }
    if (!stays) {
      for (auto it = g_streams.begin(); it != g_streams.end();) {
        if (it->first.peer == old.id) {
          closesocket(it->second);
          it = g_streams.erase(it);
        } else {
          ++it;
        }
      }
      api::CloseSession(old.id);
    }
  }
  g_peers = std::move(next);
  g_active = !g_peers.empty();
}

void OnMessage(uint8_t topic, MessageFn fn) { g_listeners[topic] = fn; }

void SendToAll(uint8_t topic, const void* data, size_t size) {
  std::vector<uint64_t> peers;
  {
    std::lock_guard lock(g_mutex);
    for (const PeerInfo& p : g_peers) {
      peers.push_back(p.id);
    }
  }
  const Header h{Kind::Mod, topic, 0, 0, 0};
  for (const uint64_t id : peers) {
    SendFrame(id, h, data, size, true, kTcpChannel);
  }
}

bool HasPeers() {
  std::lock_guard lock(g_mutex);
  return !g_peers.empty();
}

bool IsPeer(uint64_t steamId) {
  std::lock_guard lock(g_mutex);
  return PeerById(steamId) != nullptr;
}

std::string FakeIpText(uint64_t steamId) { return IpText(FakeIpFor(steamId)); }

}  // namespace so::steam_tunnel
