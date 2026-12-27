#include "mod/room_finder.hpp"

#include "core/log.hpp"

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

namespace so::room_finder {
namespace {

using namespace game::net;

constexpr int32_t kSearchTimeout = 200;  // El mismo valor que usa FindGameUI.

// El juego llama al callback desde su propio hilo; el mod lee desde el suyo.
std::atomic<int> g_roomsFound{0};
std::atomic<bool> g_finished{false};
std::mutex g_roomMutex;
std::optional<Room> g_firstRoom;

template <class Fn>
Fn GameFunction(const memory::Module& exe, uintptr_t rva) {
  return reinterpret_cast<Fn>(exe.base + rva);
}

// Muestra los bytes de una partida en hexadecimal y, al lado, los que son letras.
void LogRoom(const Room& room) {
  for (size_t row = 0; row < room.size(); row += 16) {
    std::string hex;
    std::string text;
    for (size_t i = row; i < row + 16 && i < room.size(); ++i) {
      hex += std::format("{:02X} ", room[i]);
      text += (room[i] >= 32 && room[i] < 127) ? static_cast<char>(room[i]) : '.';
    }
    log::Info("  +0x{:02X}: {} {}", row, hex, text);
  }
}

void OnRoomFound(const void* room, uintptr_t unknown, void* /*context*/) {
  if (!room) {
    log::Info("[LAN] Búsqueda terminada: {} partidas encontradas (dato extra 0x{:X})", g_roomsFound.load(), unknown);
    g_finished = true;
    return;
  }
  const int number = ++g_roomsFound;
  Room copy{};
  if (!memory::SafeCopy(reinterpret_cast<uintptr_t>(room), copy.data(), copy.size())) {
    log::Warn("[LAN] Partida {} encontrada, pero no pude leer sus datos", number);
    return;
  }
  const uint8_t* ip = copy.data() + kRoomHostAddressOffset + kAddressIpOffset;
  log::Info("[LAN] Partida {} encontrada en {}.{}.{}.{} (dato extra 0x{:X}):", number, ip[0], ip[1], ip[2], ip[3],
            unknown);
  LogRoom(copy);
  if (number == 1) {
    std::lock_guard lock(g_roomMutex);
    g_firstRoom = copy;
  }
}

}  // namespace

bool Start(const memory::Module& exe) {
  if (memory::SafeRead<uintptr_t>(exe.base + kRoomListLanRva).value_or(0) == 0) {
    log::Warn("[LAN] El buscador LAN no existe (¿falta -lan en commandline.txt?). No busco.");
    return false;
  }
  g_roomsFound = 0;
  g_finished = false;
  {
    std::lock_guard lock(g_roomMutex);
    g_firstRoom.reset();
  }

  // Los parámetros viven en una variable estática y no en la pila: el juego
  // podría seguir usándolos cuando esta función ya terminó.
  alignas(16) static std::array<uint8_t, 0x200> params{};
  static_assert(sizeof(params) >= kParamsSize);
  params.fill(0);

  GameFunction<RoomListParamsCtorFn>(exe, kRoomListParamsCtorRva)(params.data());
  const int32_t timeout = kSearchTimeout;
  std::memcpy(params.data() + kParamsTimeoutOffset, &timeout, sizeof(timeout));
  params[kParamsUnknownB1Offset] = 0;
  params[kParamsLocalPlayersOffset] = 1;
  GameFunction<RoomListParamsSetFn>(exe, kRoomListParamsSetRva)(params.data(), 0);
  params[kParamsLanOffset] = 1;

  log::Info("[LAN] Pidiendo al juego que busque partidas en la red local...");
  const bool started = GameFunction<RoomListStartFn>(exe, kRoomListStartRva)(params.data(), &OnRoomFound, nullptr);
  log::Info("[LAN] RoomList_Start devolvió {}", started ? "true (búsqueda en marcha)" : "false");
  return started;
}

bool Finished() {
  return g_finished;
}

int RoomsFound() {
  return g_roomsFound;
}

std::optional<Room> FirstRoom() {
  std::lock_guard lock(g_roomMutex);
  return g_firstRoom;
}

}  // namespace so::room_finder
