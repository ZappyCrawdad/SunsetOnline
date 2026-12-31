#include "mod/guest_missions.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/actors.hpp"
#include "game/game_info.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/own_pace.hpp"
#include "mod/steam_tunnel.hpp"

#include <array>
#include <cstring>
#include <mutex>
#include <vector>

namespace so::guest_missions {
namespace {

constexpr uint8_t kTopic = 9;  // El de este módulo en steam_tunnel.

enum class Request : uint32_t { Accept = 1, Abandon = 2 };
struct Message {
  Request request;
  uint32_t mission;
};
static_assert(sizeof(Message) == 8);

constexpr uintptr_t kMissionManagerRva = 0x39E5BD0;

// OpenStartScreen(gestor, misión, personaje): abre la pantalla de la misión en la PC de ese
// personaje. El guion siempre pasa el del anfitrión.
constexpr uintptr_t kOpenStartScreenRva = 0x2CA300;
constexpr uintptr_t kOpenStartScreenCallRva = 0x30FD12;
using OpenStartScreenFn = void (*)(void* manager, const char* mission, void* hero);

// SetPrimaryMission(gestor, misión, bandera): en el anfitrión, además, el guion de la misión
// continúa. La llamada es la del botón de la pantalla.
constexpr uintptr_t kSetPrimaryRva = 0x2C9ED0;
constexpr uintptr_t kAcceptCallRva = 0x4EB14F;
using SetPrimaryFn = void (*)(void* manager, uint32_t mission, bool flag);

// Abandon(gestor, misión): recarga la ciudad sin la misión. En un invitado no hace nada.
constexpr uintptr_t kAbandonRva = 0x2C92C0;
constexpr std::array<uint8_t, 14> kAbandonExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x89, 0x54, 0x24, 0x10,        // mov [rsp+0x10], edx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using AbandonFn = void (*)(void* manager, uint32_t mission);

// La lista de actividades del menú de pausa. En la campaña pregunta por el estado de cada misión en
// tu propia partida; en un invitado eso no es la ciudad que está jugando. El juego tiene otra
// función igual que mira la partida en marcha, y es la que usa en Chaos Squad.
constexpr uintptr_t kOwnStateRva = 0x2C55D0;
constexpr uintptr_t kSessionStateRva = 0x1241140;
constexpr std::array<uintptr_t, 3> kListStateCalls{0x4DFAA6, 0x4E0D7B, 0x4E215E};
using MissionStateFn = int (*)(void* manager, uint32_t mission);
// Al elegir otra misión de la lista, el menú primero abandona la que estaba en marcha.
constexpr uintptr_t kAbandonFromListCallRva = 0x4FB8D0;

uintptr_t g_base = 0;
std::array<bool, kListStateCalls.size()> g_listHooked{};
bool g_abandonFromListHooked = false;
bool g_openHooked = false;
bool g_acceptHooked = false;
bool g_abandonHooked = false;
AbandonFn g_abandon = nullptr;

std::mutex g_inboxMutex;
std::vector<Message> g_inbox;  // Lo llena el hilo del túnel y lo vacía el del juego.

bool InStoryGroup() { return !game::session::PlayingAlone(g_base) && !game::session::IsChaosSquad(g_base); }

bool GuestInStory() { return InStoryGroup() && game::session::IsGuest(g_base); }

void AskHost(Request request, uint32_t mission) {
  const Message message{request, mission};
  steam_tunnel::SendToAll(kTopic, &message, sizeof(message));
}

void OpenStartScreen(void* manager, const char* mission, void* hero) {
  // Sin la sala de Steam no podría avisarnos de que aceptó: entonces, como en el original.
  if (InStoryGroup() && steam_tunnel::HasPeers()) {
    if (void* theirs = game::actors::FindByRef(g_base, own_pace::MissionHero())) {
      log::Info("[Misión] La misión {} es de un jugador que está lejos: su pantalla se abre en su PC", mission);
      hero = theirs;
    }
  }
  reinterpret_cast<OpenStartScreenFn>(g_base + kOpenStartScreenRva)(manager, mission, hero);
}

void Accept(void* manager, uint32_t mission, bool flag) {
  reinterpret_cast<SetPrimaryFn>(g_base + kSetPrimaryRva)(manager, mission, flag);
  if (GuestInStory()) {
    log::Info("[Misión] Acepté la misión 0x{:08X}; le aviso al anfitrión", mission);
    AskHost(Request::Accept, mission);
  }
}

void AbandonDetour(void* manager, uint32_t mission) {
  if (GuestInStory()) {
    log::Info("[Misión] Le pido al anfitrión abandonar la misión 0x{:08X}", mission);
    AskHost(Request::Abandon, mission);
    return;
  }
  g_abandon(manager, mission);
}

int ListState(void* manager, uint32_t mission) {
  const uintptr_t source = GuestInStory() ? kSessionStateRva : kOwnStateRva;
  return reinterpret_cast<MissionStateFn>(g_base + source)(manager, mission);
}

void AbandonFromList(void* manager, uint32_t mission) {
  if (GuestInStory()) {
    log::Info("[Misión] Elijo otra misión de la lista; la que está en marcha en el grupo sigue");
    return;
  }
  reinterpret_cast<AbandonFn>(g_base + kAbandonRva)(manager, mission);
}

void OnMessage(uint64_t, const uint8_t* data, size_t size) {
  Message message{};
  if (size != sizeof(message)) {
    return;
  }
  std::memcpy(&message, data, sizeof(message));
  std::lock_guard lock(g_inboxMutex);
  g_inbox.emplace_back(message.request, message.mission);
}

void OnFrame() {
  std::vector<Message> messages;
  {
    std::lock_guard lock(g_inboxMutex);
    messages.swap(g_inbox);
  }
  for (const auto& [request, mission] : messages) {
    // Los demás invitados también reciben el aviso; solo le toca al anfitrión.
    if (!InStoryGroup() || !game::session::IsHost(g_base) || !game::IsCurrentMode({g_base}, game::GameMode::Gameplay)) {
      continue;
    }
    void* manager = reinterpret_cast<void*>(g_base + kMissionManagerRva);
    if (request == Request::Accept) {
      log::Info("[Misión] Un invitado aceptó la misión 0x{:08X}", mission);
      reinterpret_cast<SetPrimaryFn>(g_base + kSetPrimaryRva)(manager, mission, false);
    } else if (request == Request::Abandon && g_abandon) {
      log::Info("[Misión] Un invitado abandona la misión 0x{:08X}", mission);
      g_abandon(manager, mission);
    }
  }
}

// Devuelve true cuando ya no hay que volver a intentarlo.
bool Redirect(uintptr_t call, uintptr_t target, const void* replacement, const char* what) {
  const auto result = hook::RedirectCall(g_base + call, g_base + target, replacement);
  if (result == hook::CallHookResult::Failed) {
    log::Error("[Misión] No pude vigilar {}; las misiones de los invitados fallarán", what);
  }
  return result != hook::CallHookResult::NotReady;
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  steam_tunnel::OnMessage(kTopic, &OnMessage);
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  g_openHooked = g_openHooked || Redirect(kOpenStartScreenCallRva, kOpenStartScreenRva,
                                          reinterpret_cast<const void*>(&OpenStartScreen), "la pantalla de una misión");
  g_acceptHooked = g_acceptHooked || Redirect(kAcceptCallRva, kSetPrimaryRva, reinterpret_cast<const void*>(&Accept),
                                              "el botón de empezar una misión");
  for (size_t i = 0; i < kListStateCalls.size(); ++i) {
    g_listHooked[i] = g_listHooked[i] || Redirect(kListStateCalls[i], kOwnStateRva, reinterpret_cast<const void*>(&ListState),
                                                  "la lista de actividades");
  }
  g_abandonFromListHooked = g_abandonFromListHooked ||
                            Redirect(kAbandonFromListCallRva, kAbandonRva, reinterpret_cast<const void*>(&AbandonFromList),
                                     "elegir otra misión de la lista");
  if (!g_abandonHooked) {
    g_abandonHooked = hook::Install("Misión", "abandonar una misión", g_base + kAbandonRva, kAbandonExpected, &AbandonDetour,
                                    &g_abandon);
  }
}

}  // namespace so::guest_missions
