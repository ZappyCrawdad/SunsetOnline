#include "mod/steam_lobby.hpp"

#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/lobby.hpp"
#include "game/net_info.hpp"
#include "game/session.hpp"
#include "game/steam.hpp"
#include "game/steam_lobby_api.hpp"
#include "mod/chaos_lobby.hpp"
#include "mod/chaos_session.hpp"
#include "mod/guest_exit.hpp"
#include "mod/hud_notice.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/lan_host.hpp"
#include "mod/lan_role.hpp"
#include "mod/steam_tunnel.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <optional>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <vector>

namespace so::steam_lobby {
namespace {

namespace api = steam::api;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// Steam tarda un poco en abrir el camino entre las dos PCs.
constexpr auto kJoinDelay = 3s;
// Al cargar la ciudad la sesión puede cortarse un momento: no cerramos la sala por eso.
constexpr auto kHostGoneAfter = 15s;

constexpr auto kHostAgainAfter = 5s;

constexpr int kMaxPlayers = 4;
constexpr const char* kIpKey = "ip";
constexpr const char* kStageKey = "caos";  // Lo que hace el anfitrión: ver HostStage.
constexpr const char* kStageLobby = "sala";
constexpr const char* kStagePlaying = "jugando";
constexpr const char* kStageCampaign = "campaña";

memory::Module g_exe{};
bool g_hosts = false;
bool g_tunnelReady = false;

std::atomic<uint64_t> g_lobby{0};  // La pantalla de la sala también pregunta, desde el hilo del juego.
api::CallHandle g_call = 0;  // Crear o entrar a una sala, mientras no termine.
bool g_callIsJoin = false;
std::atomic<uint64_t> g_wantedLobby{0};  // Invitación aceptada que falta atender.
std::atomic<HostStage> g_hostStage{HostStage::None};
std::atomic<bool> g_inviteWaiting{false};
std::atomic<bool> g_inHostsLobby{false};
std::atomic<bool> g_leaveRequested{false};
std::atomic<bool> g_inviteWhenReady{false};  // Abrir la ventana de invitar cuando exista la sala.
std::atomic<bool> g_busyHandled{false};  // Ya atendimos que la invitación llegó en plena partida.
std::string g_sharedIp;
std::string g_sharedStage;
std::set<uint64_t> g_knownMembers;
bool g_keyWasDown = false;
std::optional<Clock::time_point> g_joinAt;        // Cuándo pedir unirse a la partida.
std::optional<Clock::time_point> g_ungroupedSince;  // Invitado sin grupo, en el menú principal.
std::optional<Clock::time_point> g_noSessionSince;  // Anfitrión: desde cuándo no hay sesión.

uint32_t LocalIp() {
  return memory::SafeRead<uint32_t>(g_exe.base + game::net::kConfigRva + game::net::kLocalIpOffset).value_or(0);
}

bool InSession() {
  return memory::SafeRead<uint32_t>(g_exe.base + game::net::kGameNetStateRva).value_or(0) ==
         game::net::kGameNetStateInSession;
}

std::string IpText(uint32_t ip) {
  const auto* b = reinterpret_cast<const uint8_t*>(&ip);
  return std::format("{}.{}.{}.{}", b[0], b[1], b[2], b[3]);
}

uint32_t ParseIp(const std::string& text) {
  unsigned a = 0, b = 0, c = 0, d = 0;
  if (sscanf_s(text.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
    return 0;
  }
  const uint8_t bytes[4] = {static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c),
                            static_cast<uint8_t>(d)};
  uint32_t ip = 0;
  std::memcpy(&ip, bytes, 4);
  return ip;
}

bool InMainMenu() {
  return game::IsCurrentMode(g_exe, game::GameMode::Lobby) &&
         game::lobby::IsWaiting(reinterpret_cast<void*>(g_exe.base + game::lobby::kRva));
}

// El papel solo cambia en el menú principal: ahí todavía no hay ninguna partida que cortar.
bool SwitchRoleInMenu(LanRole role) {
  if (lan_role::Current() == role) {
    return true;
  }
  if (!lan_role::CanSwitch() || !InMainMenu()) {
    return false;
  }
  lan_role::Switch();
  RehostFromMenu();
  return true;
}

// Qué hace esta PC (anfitriona). Cargar Pelotón Caos cuenta como seguir en su sala.
std::string MyStage() {
  const bool playing = game::IsCurrentMode(g_exe, game::GameMode::Gameplay);
  if (chaos_session::Active() && playing) {
    return kStagePlaying;
  }
  const bool loading = chaos_session::Active() && !InMainMenu();
  if (chaos_lobby::IsOpen() || chaos_session::Starting() || loading) {
    return kStageLobby;
  }
  return playing ? kStageCampaign : "";
}

HostStage ReadHostStage() {
  const std::string stage = api::MemberData(g_lobby, api::LobbyOwner(g_lobby), kStageKey);
  return stage == kStageLobby      ? HostStage::Lobby
         : stage == kStagePlaying  ? HostStage::Playing
         : stage == kStageCampaign ? HostStage::Campaign
                                   : HostStage::None;
}

void ShareStage() {
  if (!g_hosts) {
    g_hostStage = ReadHostStage();
  } else if (const std::string stage = MyStage(); stage != g_sharedStage) {
    api::SetMemberData(g_lobby, kStageKey, stage);
    g_sharedStage = stage;
  }
}

void OnJoinRequest(uint64_t lobby) {
  g_busyHandled = false;
  g_wantedLobby = lobby;
}

// La invitación llegó mientras esta PC juega su propia partida como anfitriona.
void LeaveOwnGame() {
  if (g_busyHandled || !game::IsCurrentMode(g_exe, game::GameMode::Gameplay)) {
    return;  // Si aún carga, esperamos a que entre.
  }
  g_busyHandled = true;
  if (lan_role::CanSwitch() && game::session::PlayingAlone(g_exe.base)) {
    log::Info("[Steam] Dejo tu partida y voy al menú principal para unirte a la sala de tu amigo");
    guest_exit::RequestMainMenu();
  } else {
    log::Warn("[Steam] Hay más jugadores en tu partida. Sal al menú principal y te uno a la sala de tu amigo");
  }
}

void OnSessionRequest(uint64_t user) {
  if (steam_tunnel::IsPeer(user)) {
    api::AcceptSession(user);
  }
}

void Leave(const char* why) {
  if (g_lobby != 0) {
    log::Info("[Steam] Salgo de la sala de Steam ({})", why);
    api::LeaveLobby(g_lobby);
  }
  if (g_hosts) {
    api::SetJoinText("");
  }
  g_lobby = 0;
  g_sharedIp.clear();
  g_sharedStage.clear();
  g_hostStage = HostStage::None;
  g_inHostsLobby = false;
  g_inviteWaiting = false;
  g_knownMembers.clear();
  g_joinAt.reset();
  steam_tunnel::SetPeers(steam::MyId(), LocalIp(), {});
}

void FinishCall() {
  if (g_call == 0) {
    return;
  }
  if (g_callIsJoin) {
    api::LobbyEnter result{};
    const auto state = api::Poll(g_call, &result, sizeof(result), api::kLobbyEnterId);
    if (state == api::CallState::Pending) {
      return;
    }
    g_call = 0;
    if (state == api::CallState::Failed || result.response != 1) {
      log::Warn("[Steam] No pude entrar a la sala (respuesta {})", result.response);
      return;
    }
    g_lobby = result.lobby;
    g_inHostsLobby = true;
    log::Info("[Steam] Entré a la sala de {}. En cuanto estés dentro de tu partida, me uno",
              api::FriendName(api::LobbyOwner(g_lobby)));
    g_joinAt = Clock::now() + kJoinDelay;
    g_inviteWaiting = true;
    return;
  }
  api::LobbyCreated result{};
  const auto state = api::Poll(g_call, &result, sizeof(result), api::kLobbyCreatedId);
  if (state == api::CallState::Pending) {
    return;
  }
  g_call = 0;
  if (state == api::CallState::Failed || result.result != 1) {
    log::Warn("[Steam] No pude crear la sala de Steam (resultado {})", result.result);
    return;
  }
  g_lobby = result.lobby;
  api::SetLobbyData(g_lobby, "juego", "SunsetOnline");
  api::SetJoinText(std::format("+connect_lobby {}", result.lobby));
  log::Info("[Steam] Sala de Steam creada. Invita a tus amigos con Ctrl + F10 o desde Steam (Shift + Tab)");
}

void UpdateMembers() {
  const uint64_t me = steam::MyId();
  const uint32_t myIp = LocalIp();
  if (const std::string ip = IpText(myIp); myIp != 0 && ip != g_sharedIp) {
    api::SetMemberData(g_lobby, kIpKey, ip);
    g_sharedIp = ip;
  }
  std::vector<steam_tunnel::Peer> peers;
  std::set<uint64_t> members;
  const int count = api::MemberCount(g_lobby);
  for (int i = 0; i < count; ++i) {
    const uint64_t member = api::MemberAt(g_lobby, i);
    if (member == 0 || member == me) {
      continue;
    }
    members.insert(member);
    peers.push_back({member, ParseIp(api::MemberData(g_lobby, member, kIpKey))});
    if (!g_knownMembers.contains(member)) {
      log::Info("[Steam] {} está en la sala (en el túnel es {})", api::FriendName(member),
                steam_tunnel::FakeIpText(member));
    }
  }
  for (const uint64_t old : g_knownMembers) {
    if (!members.contains(old)) {
      log::Info("[Steam] {} salió de la sala", api::FriendName(old));
    }
  }
  g_knownMembers = std::move(members);
  steam_tunnel::SetPeers(me, myIp, peers);
}

void CheckInviteKey() {
  const bool down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_F10) & 0x8000);
  const bool pressed = down && !g_keyWasDown;
  g_keyWasDown = down;
  if (!pressed) {
    return;
  }
  OpenInvite();
}

}  // namespace

void Init(const memory::Module& exe) { g_exe = exe; }

std::vector<Member> OtherMembers() {
  std::vector<Member> members;
  const uint64_t lobby = g_lobby;
  const uint64_t me = steam::MyId();
  const int count = lobby != 0 ? api::MemberCount(lobby) : 0;
  const uint64_t owner = lobby != 0 ? api::LobbyOwner(lobby) : 0;
  for (int i = 0; i < count; ++i) {
    if (const uint64_t id = api::MemberAt(lobby, i); id != 0 && id != me) {
      members.push_back({id, api::FriendName(id), id == owner});
    }
  }
  return members;
}

HostStage HostChaosStage() { return g_hostStage; }
bool InHostsLobby() { return g_inHostsLobby; }
void LeaveGroup() { g_leaveRequested = true; }
bool InviteWaiting() { return g_inviteWaiting; }
bool TakeInvite() { return g_inviteWaiting.exchange(false); }

void OpenInvite() {
  const uint64_t lobby = g_lobby;
  if (lobby == 0) {
    if (SwitchRoleInMenu(LanRole::Host)) {
      g_inviteWhenReady = true;
      log::Info("[Steam] Creo la sala de Steam; la ventana de invitar se abre en cuanto exista");
    } else {
      log::Info("[Steam] No puedo invitar: esta partida empezó sin sala. Sal al menú principal e invita desde ahí");
      hud_notice::Show([](bool spanish) {
        return spanish ? hud_notice::Notice{"Invitar", "Sal al menú principal y vuelve a entrar para poder invitar."}
                       : hud_notice::Notice{"Invite", "Exit to the main menu and come back in to be able to invite."};
      });
    }
    return;
  }
  log::Info("[Steam] Abro la ventana de invitar amigos");
  api::OpenInviteDialog(lobby);
}

void Tick() {
  if (!api::Ready()) {
    if (!api::Init()) {
      return;
    }
    api::OnJoinRequest(&OnJoinRequest);
    api::OnSessionRequest(&OnSessionRequest);
    if (const auto lobby = api::LobbyFromCommandLine()) {
      log::Info("[Steam] El juego se abrió desde una invitación de Steam");
      g_wantedLobby = *lobby;
    }
  }
  if (!g_tunnelReady) {
    g_tunnelReady = steam_tunnel::Install(g_exe);
    if (!g_tunnelReady) {
      return;
    }
  }
  CheckInviteKey();
  FinishCall();
  if (g_call == 0 && g_leaveRequested.exchange(false) && g_lobby != 0) {
    Leave("el jugador dejó el grupo");
    CancelJoin();
    SwitchRoleInMenu(LanRole::Host);  // Otra vez por su cuenta: puede empezar e invitar.
  }
  // Steam le pasa la sala a otro cuando su dueño se va. Sin anfitrión ya no hay grupo.
  if (!g_hosts && g_call == 0 && g_lobby != 0 && api::LobbyOwner(g_lobby) == steam::MyId()) {
    Leave("el anfitrión cerró la sala");
    CancelJoin();
  }
  // Un invitado sin grupo ya no es invitado: en el menú principal vuelve a ser su propio anfitrión.
  // Esperamos un poco, porque al unirse a otro también se pasa por el menú un momento.
  if (g_hosts || g_lobby != 0 || g_call != 0 || g_wantedLobby != 0 || JoinRequested() || !InMainMenu()) {
    g_ungroupedSince.reset();
  } else if (!g_ungroupedSince) {
    g_ungroupedSince = Clock::now();
  } else if (Clock::now() - *g_ungroupedSince > kHostAgainAfter) {
    SwitchRoleInMenu(LanRole::Host);
  }
  // Con una llamada a medias esperamos: así sabemos de qué sala hay que salir.
  if (const bool hosts = lan_role::Current() == LanRole::Host; hosts != g_hosts && g_call == 0) {
    Leave("cambiaste entre anfitrión e invitado");
    g_hosts = hosts;
  }

  // Con una llamada a medias, la invitación espera su turno.
  if (const uint64_t wanted = g_call == 0 ? g_wantedLobby.exchange(0) : 0; wanted != 0) {
    if (g_hosts) {
      if (wanted == g_lobby) {
        log::Info("[Steam] Esa invitación es de tu propia sala");
      } else {
        // La sala nueva espera: al cambiar de papel (abajo, en la siguiente vuelta) entramos.
        g_wantedLobby = wanted;
        if (!SwitchRoleInMenu(LanRole::JoinOnKey)) {
          LeaveOwnGame();
        }
      }
    } else if (wanted != g_lobby) {
      Leave("voy a otra sala");
      log::Info("[Steam] Entrando a la sala de Steam...");
      g_call = api::JoinLobby(wanted);
      g_callIsJoin = true;
    } else if (!game::session::PlayingAlone(g_exe.base)) {
      log::Info("[Steam] Ya estás en la partida de esa sala");
    } else {
      // Saliste de la partida, pero no de la sala: solo falta volver a unirse.
      log::Info("[Steam] Ya estaba en esa sala; me uno otra vez a la partida");
      g_joinAt = Clock::now() + kJoinDelay;
      g_inviteWaiting = true;
    }
  }

  const bool inSession = InSession();
  if (g_hosts && inSession && g_lobby == 0 && g_call == 0) {
    g_call = api::CreateFriendsLobby(kMaxPlayers);
    g_callIsJoin = false;
  }
  if (g_lobby == 0) {
    return;
  }
  if (g_hosts) {
    if (inSession) {
      g_noSessionSince.reset();
    } else if (!g_noSessionSince) {
      g_noSessionSince = Clock::now();
    } else if (Clock::now() - *g_noSessionSince > kHostGoneAfter) {
      Leave("cerraste la partida");
      return;
    }
  }
  UpdateMembers();
  ShareStage();
  if (g_hosts && g_inviteWhenReady.exchange(false)) {
    OpenInvite();
  }
  if (game::IsCurrentMode(g_exe, game::GameMode::Gameplay)) {
    g_inviteWaiting = false;  // Ya está en una partida: se une desde ahí, sin pasar por la sala.
  }
  // Si el anfitrión sigue en la sala de Pelotón Caos, todavía no hay partida a la que unirse.
  const bool hostReady = g_hostStage != HostStage::Lobby;
  if (g_joinAt && Clock::now() >= *g_joinAt && !g_knownMembers.empty() && hostReady) {
    g_joinAt.reset();
    RequestJoin();
  }
}

}  // namespace so::steam_lobby
