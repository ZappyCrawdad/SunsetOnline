#include "mod/net_watcher.hpp"

#include "core/log.hpp"
#include "game/net_info.hpp"

#include <string>

namespace so {
namespace {

static_assert(sizeof(std::array<uint8_t, 0x20>) == game::net::kConfigSize);

const char* YesNo(uint8_t value) {
  return value ? "sí" : "no";
}

std::string Hex(const std::array<uint8_t, 0x20>& bytes) {
  std::string text;
  for (size_t i = 0; i < bytes.size(); ++i) {
    text += std::format("{}{:02X}", i == 0 ? "" : " ", bytes[i]);
  }
  return text;
}

}  // namespace

NetWatcher::NetWatcher(const memory::Module& exe) : exe_(exe) {
  last_ = Read();
  Report(last_);
}

void NetWatcher::Tick() {
  const Snapshot now = Read();
  if (!(now == last_)) {
    log::Info("La red del juego cambió:");
    Report(now);
    last_ = now;
  }
}

NetWatcher::Snapshot NetWatcher::Read() const {
  Snapshot snapshot;
  snapshot.valid = memory::SafeCopy(exe_.base + game::net::kConfigRva, snapshot.config.data(), snapshot.config.size());
  snapshot.roomListLan = memory::SafeRead<uintptr_t>(exe_.base + game::net::kRoomListLanRva).value_or(0);
  if (snapshot.roomListLan) {
    snapshot.roomListSearching =
        memory::SafeRead<uint32_t>(snapshot.roomListLan + game::net::kRoomListSearchStateOffset).value_or(0);
    snapshot.roomListHosts =
        memory::SafeRead<uint32_t>(snapshot.roomListLan + game::net::kRoomListHostCountOffset).value_or(0);
  }
  snapshot.gameNet = memory::SafeRead<uintptr_t>(exe_.base + game::net::kGameNetRva).value_or(0);
  snapshot.gameNetState = memory::SafeRead<uint32_t>(exe_.base + game::net::kGameNetStateRva).value_or(0);
  if (snapshot.gameNet) {
    snapshot.gameNetMode =
        memory::SafeRead<uint16_t>(snapshot.gameNet + game::net::kGameNetModeOffset).value_or(0);
    snapshot.session = memory::SafeRead<uintptr_t>(snapshot.gameNet + game::net::kGameNetSessionOffset).value_or(0);
  }
  if (snapshot.session) {
    snapshot.sessionPeers =
        memory::SafeRead<uint32_t>(snapshot.session + game::net::kSessionPeerCountOffset).value_or(0);
    snapshot.sessionFlags = memory::SafeRead<uint32_t>(snapshot.session + game::net::kSessionFlagsOffset).value_or(0);
  }
  if (snapshot.roomListLan) {
    memory::SafeCopy(snapshot.roomListLan + game::net::kRoomListSessionsOffset, snapshot.advertised.data(),
                     sizeof(snapshot.advertised));
  }
  return snapshot;
}

void NetWatcher::Report(const Snapshot& s) {
  if (!s.valid) {
    log::Warn("[red] No pude leer g_netConfig");
    return;
  }
  using namespace game::net;
  const auto& c = s.config;
  log::Info("[red] Red activada: {} | Modo LAN: {} | Winsock: {} | Iniciada: {}", YesNo(c[kEnabledOffset]),
            YesNo(c[kLanOffset]), YesNo(c[kWinsockStartedOffset]), YesNo(c[kInitializedOffset]));
  log::Info("[red] IP local: {}.{}.{}.{} | Buscador LAN: {}", c[kLocalIpOffset], c[kLocalIpOffset + 1],
            c[kLocalIpOffset + 2], c[kLocalIpOffset + 3],
            s.roomListLan ? std::format("existe (0x{:X})", s.roomListLan) : std::string("no existe"));
  if (s.roomListLan) {
    log::Info("[red] Buscador LAN: buscando = {} | partidas propias anunciadas = {}", s.roomListSearching,
              s.roomListHosts);
  }
  log::Info("[red] GameNet: {} | estado = {}",
            s.gameNet ? std::format("existe (0x{:X})", s.gameNet) : std::string("no existe"), s.gameNetState);
  if (s.gameNet) {
    log::Info("[red] GameNet: modo = 0x{:04X} | sesión = {}", s.gameNetMode,
              s.session ? std::format("0x{:X} (conexiones = {}, flags = 0x{:X})", s.session, s.sessionPeers,
                                      s.sessionFlags)
                        : std::string("ninguna"));
  }
  if (s.roomListLan) {
    log::Info("[red] Buscador LAN: sesiones anunciables = 0x{:X}, 0x{:X}", s.advertised[0], s.advertised[1]);
  }
  // Los bytes en bruto, para seguir investigando los campos que aún no conocemos.
  log::Info("[red] g_netConfig = {}", Hex(c));
}

}  // namespace so
