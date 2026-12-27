// winsock2.h tiene que ir antes que windows.h.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "core/winsock_spy.hpp"

#include "core/import_hook.hpp"
#include "core/log.hpp"

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>

#if defined(_MSC_VER)
#include <intrin.h>
#define SO_RETURN_ADDRESS() reinterpret_cast<uintptr_t>(_ReturnAddress())
#else
#define SO_RETURN_ADDRESS() reinterpret_cast<uintptr_t>(__builtin_return_address(0))
#endif

namespace so::winsock_spy {
namespace {

memory::Module g_target;
std::string g_label;

// --- Evitar llenar el log -------------------------------------------------
// Un juego puede llamar a recvfrom() miles de veces por segundo. Para cada
// pareja (función, sitio del juego que llama) apuntamos las primeras veces y
// luego solo una de cada kEvery.
constexpr int kFirstCalls = 5;
constexpr int kEvery = 1000;

std::mutex g_countsMutex;
std::unordered_map<uint64_t, int> g_counts;

// Devuelve el número de llamada si hay que apuntarla, o 0 si no.
int ShouldLog(int functionId, uintptr_t caller) {
  const uint64_t key = (static_cast<uint64_t>(functionId) << 56) ^ caller;
  std::lock_guard lock(g_countsMutex);
  const int count = ++g_counts[key];
  return (count <= kFirstCalls || count % kEvery == 0) ? count : 0;
}

std::string Caller(uintptr_t address) {
  return memory::Describe(g_target, address, g_label);
}

// Convertimos a mano (en vez de ntohs/inet_ntop) para no depender de ws2_32
// desde dentro de un gancho de ws2_32.
uint16_t SwapBytes(uint16_t value) {
  return static_cast<uint16_t>((value >> 8) | (value << 8));
}

std::string FormatAddress(const sockaddr* address, int length) {
  if (!address || length < static_cast<int>(sizeof(sockaddr_in)) || address->sa_family != AF_INET) {
    return "(sin dirección IPv4)";
  }
  const auto* in = reinterpret_cast<const sockaddr_in*>(address);
  const auto* ip = reinterpret_cast<const uint8_t*>(&in->sin_addr);
  return std::format("{}.{}.{}.{}:{}", ip[0], ip[1], ip[2], ip[3], SwapBytes(in->sin_port));
}

const char* SocketType(int type) {
  switch (type) {
    case SOCK_STREAM: return "TCP";
    case SOCK_DGRAM:  return "UDP";
    default:          return "otro";
  }
}

// --- Funciones originales y nuestras versiones ----------------------------
// Cada gancho: 1) llama a la original, 2) apunta lo que pasó, 3) devuelve lo
// mismo que la original. Así el juego no nota ninguna diferencia.

enum FunctionId { kSocket = 1, kBind, kConnect, kListen, kAccept, kSendTo, kRecvFrom, kSetSockOpt, kSend, kRecv };

decltype(&::socket) g_socket = nullptr;
decltype(&::bind) g_bind = nullptr;
decltype(&::connect) g_connect = nullptr;
decltype(&::listen) g_listen = nullptr;
decltype(&::accept) g_accept = nullptr;
decltype(&::sendto) g_sendto = nullptr;
decltype(&::recvfrom) g_recvfrom = nullptr;
decltype(&::setsockopt) g_setsockopt = nullptr;
decltype(&::send) g_send = nullptr;
decltype(&::recv) g_recv = nullptr;

SOCKET WSAAPI HookSocket(int af, int type, int protocol) {
  const SOCKET result = g_socket(af, type, protocol);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (ShouldLog(kSocket, caller)) {
    log::Info("[red] socket {} creado -> {} (desde {})", SocketType(type), static_cast<uint64_t>(result),
              Caller(caller));
  }
  return result;
}

int WSAAPI HookBind(SOCKET s, const sockaddr* name, int length) {
  const int result = g_bind(s, name, length);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (ShouldLog(kBind, caller)) {
    log::Info("[red] bind socket {} en {} -> {} (desde {})", static_cast<uint64_t>(s), FormatAddress(name, length),
              result == 0 ? "OK" : "error", Caller(caller));
  }
  return result;
}

int WSAAPI HookConnect(SOCKET s, const sockaddr* name, int length) {
  const int result = g_connect(s, name, length);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (ShouldLog(kConnect, caller)) {
    log::Info("[red] connect socket {} a {} -> {} (desde {})", static_cast<uint64_t>(s),
              FormatAddress(name, length), result, Caller(caller));
  }
  return result;
}

int WSAAPI HookListen(SOCKET s, int backlog) {
  const int result = g_listen(s, backlog);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (ShouldLog(kListen, caller)) {
    log::Info("[red] listen socket {} (esperando conexiones) -> {} (desde {})", static_cast<uint64_t>(s),
              result == 0 ? "OK" : "error", Caller(caller));
  }
  return result;
}

SOCKET WSAAPI HookAccept(SOCKET s, sockaddr* address, int* length) {
  const SOCKET result = g_accept(s, address, length);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (result != INVALID_SOCKET && ShouldLog(kAccept, caller)) {
    log::Info("[red] accept: alguien se conectó desde {} (desde {})",
              FormatAddress(address, length ? *length : 0), Caller(caller));
  }
  return result;
}

int WSAAPI HookSendTo(SOCKET s, const char* buffer, int length, int flags, const sockaddr* to, int toLength) {
  const int result = g_sendto(s, buffer, length, flags, to, toLength);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (const int n = ShouldLog(kSendTo, caller)) {
    log::Info("[red] sendto {} bytes a {} -> {} (llamada {}, desde {})", length, FormatAddress(to, toLength), result,
              n, Caller(caller));
  }
  return result;
}

int WSAAPI HookRecvFrom(SOCKET s, char* buffer, int length, int flags, sockaddr* from, int* fromLength) {
  const int result = g_recvfrom(s, buffer, length, flags, from, fromLength);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  // Solo cuando llegó algo: si no hay datos, recvfrom devuelve error y eso es normal.
  if (result > 0) {
    if (const int n = ShouldLog(kRecvFrom, caller)) {
      log::Info("[red] recvfrom {} bytes de {} (llamada {}, desde {})", result,
                FormatAddress(from, fromLength ? *fromLength : 0), n, Caller(caller));
    }
  }
  return result;
}

int WSAAPI HookSetSockOpt(SOCKET s, int level, int name, const char* value, int length) {
  const int result = g_setsockopt(s, level, name, value, length);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (ShouldLog(kSetSockOpt, caller)) {
    if (level == IPPROTO_IP && name == IP_ADD_MEMBERSHIP && length >= static_cast<int>(sizeof(ip_mreq))) {
      const auto* request = reinterpret_cast<const ip_mreq*>(value);
      const auto* group = reinterpret_cast<const uint8_t*>(&request->imr_multiaddr);
      log::Info("[red] socket {} se une al grupo multicast {}.{}.{}.{} -> {} (desde {})", static_cast<uint64_t>(s),
                group[0], group[1], group[2], group[3], result == 0 ? "OK" : "error", Caller(caller));
    } else {
      log::Debug("[red] setsockopt socket {} nivel {} opción {} -> {} (desde {})", static_cast<uint64_t>(s), level,
                 name, result, Caller(caller));
    }
  }
  return result;
}

int WSAAPI HookSend(SOCKET s, const char* buffer, int length, int flags) {
  const int result = g_send(s, buffer, length, flags);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (const int n = ShouldLog(kSend, caller)) {
    log::Info("[red] send {} bytes por socket {} -> {} (llamada {}, desde {})", length, static_cast<uint64_t>(s),
              result, n, Caller(caller));
  }
  return result;
}

int WSAAPI HookRecv(SOCKET s, char* buffer, int length, int flags) {
  const int result = g_recv(s, buffer, length, flags);
  const uintptr_t caller = SO_RETURN_ADDRESS();
  if (result > 0) {
    if (const int n = ShouldLog(kRecv, caller)) {
      log::Info("[red] recv {} bytes por socket {} (llamada {}, desde {})", result, static_cast<uint64_t>(s), n,
                Caller(caller));
    }
  }
  return result;
}

// Busca la función real en ws2_32.dll, guarda su dirección y redirige el exe
// hacia nuestro gancho.
// Las funciones ya enganchadas: nombre -> dónde guardamos a quién llamar.
std::unordered_map<std::string, void**> g_hooked;

template <class Fn>
bool Hook(HMODULE ws2, const char* name, Fn& original, Fn replacement) {
  if (g_hooked.contains(name)) {
    return false;  // Ya está: no tocar (alguien pudo ponerse en medio).
  }
  original = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(ws2, name)));
  if (!original) {
    log::Warn("[red] ws2_32 no tiene {}", name);
    return false;
  }
  const int slots = hook::RedirectImport(g_target, reinterpret_cast<const void*>(original),
                                         reinterpret_cast<const void*>(replacement));
  if (slots > 0) {
    log::Info("[red] {}: {} entradas redirigidas", name, slots);
    g_hooked[name] = reinterpret_cast<void**>(&original);
  }
  return slots > 0;
}

}  // namespace

void* SwapNext(const char* name, void* next) {
  const auto it = g_hooked.find(name);
  if (it == g_hooked.end()) {
    return nullptr;
  }
  void* previous = *it->second;
  *it->second = next;
  return previous;
}

int Install(const memory::Module& target, std::string label) {
  g_target = target;
  g_label = std::move(label);

  HMODULE ws2 = GetModuleHandleW(L"ws2_32.dll");
  if (!ws2) {
    log::Warn("[red] ws2_32.dll no está cargada; no hay nada que espiar");
    return 0;
  }
  int hooked = 0;
  hooked += Hook(ws2, "socket", g_socket, &HookSocket);
  hooked += Hook(ws2, "bind", g_bind, &HookBind);
  hooked += Hook(ws2, "connect", g_connect, &HookConnect);
  hooked += Hook(ws2, "listen", g_listen, &HookListen);
  hooked += Hook(ws2, "accept", g_accept, &HookAccept);
  hooked += Hook(ws2, "sendto", g_sendto, &HookSendTo);
  hooked += Hook(ws2, "recvfrom", g_recvfrom, &HookRecvFrom);
  hooked += Hook(ws2, "setsockopt", g_setsockopt, &HookSetSockOpt);
  hooked += Hook(ws2, "send", g_send, &HookSend);
  hooked += Hook(ws2, "recv", g_recv, &HookRecv);
  return hooked;
}

}  // namespace so::winsock_spy
