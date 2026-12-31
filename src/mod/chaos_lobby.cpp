#include "mod/chaos_lobby.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/game_info.hpp"
#include "game/net_info.hpp"
#include "game/scaleform.hpp"
#include "game/session.hpp"
#include "game/steam.hpp"
#include "mod/chaos_squad.hpp"
#include "mod/frame_events.hpp"
#include "mod/lan_experiment.hpp"
#include "mod/lobby_keys.hpp"
#include "mod/steam_lobby.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <functional>
#include <random>
#include <string>

namespace so::chaos_lobby {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using game::scaleform::CommandHash;
using game::scaleform::Value;

// --- La pantalla (PopupRiotSquadMenuUI) ----------------------------------------
constexpr uintptr_t kScreenRva = 0x3C19210;
constexpr uintptr_t kFunctionsRva = 0x24B1040;  // Su tabla de funciones virtuales.
constexpr size_t kFunctionCount = 11;
constexpr size_t kUpdateSlot = 3;
constexpr size_t kActivateSlot = 4;
constexpr size_t kCommandSlot = 6;
constexpr size_t kOpenSlot = 8;
constexpr size_t kCloseSlot = 10;
constexpr uintptr_t kUpdateRva = 0x4E4BD0;
constexpr uintptr_t kActivateRva = 0x4E49A0;
constexpr uintptr_t kCommandRva = 0x4E4D40;
using ScreenFn = void (*)(void* screen);

constexpr uintptr_t kRefreshRva = 0x4E5400;  // Vuelve a mandar las opciones a la pantalla.

constexpr size_t kStateOffset = 0x74;
constexpr int kClosed = 1;
constexpr int kActive = 3;

// Las opciones de la izquierda. Cada una ocupa 0x18 bytes y empieza con "se puede usar" y "marcada".
constexpr size_t kOptionsOffset = 0xD8;
constexpr size_t kOptionSize = 0x18;
constexpr size_t kCheckedOffset = 1;
constexpr int kOptionCount = 8;
constexpr int kPublicOption = 4;        // Las cuatro primeras (0 a 3) son los distritos.
constexpr int kAllDistrictsOption = 5;

// El logro que la pantalla enseña junto a cada jugador. Se lo pregunta a Xbox una vez por jugador.
#pragma pack(push, 1)
struct OnlineId {
  uint8_t type;
  uint64_t value;
};
struct AchievementEntry {
  OnlineId id;
  bool asked;
  bool unlocked;
};
struct Member {
  char name[0x41];
  uint8_t flags;
  OnlineId id;
  uint8_t unused[0x35];
};
#pragma pack(pop)
constexpr uint8_t kSteamIdType = 1;
constexpr uint8_t kLeader = 1;
static_assert(offsetof(Member, flags) == 0x41 && offsetof(Member, id) == 0x42);
static_assert(sizeof(AchievementEntry) == 0xB);
constexpr size_t kAchievementsOffset = 0x19A;
constexpr size_t kMaxMembers = 8;

constexpr uint32_t kSearch = CommandHash("searchSelected");
constexpr uint32_t kToggle = CommandHash("toggleOption");
constexpr uint32_t kInvite = CommandHash("openInviteUI");
constexpr uint32_t kLeaveParty = CommandHash("LeaveParty");

// --- El grupo de Xbox -------------------------------------------------------------
// En PC es un objeto vacío: sin jugadores y sin líder. Mientras trabaja la pantalla, y solo
// entonces, ponemos en su lugar uno nuestro con los jugadores de la sala de Steam.
constexpr uintptr_t kPartyRva = 0x378FA60;
constexpr size_t kPartyFunctionCount = 16;
constexpr size_t kMemberCountSlot = 6;
constexpr size_t kMemberSlot = 7;
constexpr size_t kLocalMemberSlot = 8;

struct Party {
  void* const* functions = nullptr;
  std::array<Member, kMaxMembers> members{};
  int count = 0;
  int local = 0;
};

// --- Las llamadas que cambiamos ---------------------------------------------------
// "¿Es el líder?": decide si se puede buscar. La hacen kUpdate y kRefresh.
constexpr uintptr_t kIsLeaderRva = 0x18F4330;
constexpr std::array<uintptr_t, 2> kIsLeaderCallsRva{0x4E4BFA, 0x4E5469};
constexpr uintptr_t kSendOptionsCallRva = 0x4E57E5;
constexpr size_t kOfflineArgument = 2;  // "No estás conectado a Xbox Live": avisa y cierra la sala.
constexpr uint32_t kSendOptionsArguments = 5;
constexpr uintptr_t kDlcCallRva = 0x4E54C8;
constexpr uintptr_t kDlcOwnedRva = 0x5907A0;

// --- El teclado --------------------------------------------------------------------
// El juego tiene una pila de "contextos": el de arriba decide para quién son las teclas. La sala
// comparte su número con las pantallas de misión y de desafío; si una de esas se cierra mientras la
// sala está abierta, se lleva el contexto y las teclas vuelven al personaje.
constexpr uintptr_t kInputContextsRva = 0x31F4CC0;
constexpr uintptr_t kPushContextRva = 0x7AA1F0;  // (pila, contexto): lo pone arriba; si ya estaba, lo sube.
constexpr int kLobbyContext = 5;
constexpr int kGameplayContext = 1;
struct InputContexts {
  uint8_t unknown[0x10];
  int32_t top;
  std::array<int32_t, 9> stack;
};
static_assert(offsetof(InputContexts, top) == 0x10 && offsetof(InputContexts, stack) == 0x14);

constexpr auto kCloseTimeout = 3s;

uintptr_t g_base = 0;
void (*g_start)() = nullptr;
std::array<bool, kIsLeaderCallsRva.size()> g_leaderPatched{};
bool g_dlcPatched = false;
bool g_optionsPatched = false;
bool g_ready = false;
std::array<void*, kFunctionCount + 1> g_functions{};  // La primera casilla es la información de su clase.

// Solo en el hilo del juego.
Party g_party;
bool g_startWhenClosed = false;
bool g_closedToPlay = false;
bool g_allDistricts = false;
bool g_followHost = false;  // Invitado: empezar en cuanto el anfitrión esté jugando.
Clock::time_point g_startDeadline{};

template <class T>
T& Global(uintptr_t rva) {
  return *reinterpret_cast<T*>(g_base + rva);
}

int ScreenState();

uint8_t* Screen() { return reinterpret_cast<uint8_t*>(g_base + kScreenRva); }

void CallSlot(size_t slot) { (*reinterpret_cast<ScreenFn**>(Screen()))[slot](Screen()); }

bool& Checked(int option) {
  return *reinterpret_cast<bool*>(Screen() + kOptionsOffset + static_cast<size_t>(option) * kOptionSize + kCheckedOffset);
}

// --- El grupo ---------------------------------------------------------------------
int MemberCount(Party* party) { return party->count; }
Member* MemberAt(Party* party, int index) { return index >= 0 && index < party->count ? &party->members[index] : nullptr; }
Member* LocalMember(Party* party) { return MemberAt(party, party->local); }
void* Nothing() { return nullptr; }

void* const* PartyFunctions() {
  static const auto functions = [] {
    std::array<void*, kPartyFunctionCount> table;
    table.fill(reinterpret_cast<void*>(&Nothing));
    table[kMemberCountSlot] = reinterpret_cast<void*>(&MemberCount);
    table[kMemberSlot] = reinterpret_cast<void*>(&MemberAt);
    table[kLocalMemberSlot] = reinterpret_cast<void*>(&LocalMember);
    return table;
  }();
  return functions.data();
}

void AddMember(const std::string& name, uint64_t id, bool local, bool leader) {
  if (g_party.count >= static_cast<int>(kMaxMembers)) {
    return;
  }
  Member& member = g_party.members[g_party.count];
  member = {};
  const std::string shown = name.empty() ? "?" : name;  // Sin nombre, la pantalla no lo enseña.
  std::memcpy(member.name, shown.data(), std::min(shown.size(), sizeof(member.name) - 1));
  member.id = {kSteamIdType, id};
  member.flags = leader ? kLeader : 0;
  if (local) {
    g_party.local = g_party.count;
  }
  // Damos el logro por preguntado: aquí no hay a quién preguntar.
  reinterpret_cast<AchievementEntry*>(Screen() + kAchievementsOffset)[g_party.count] = {member.id, true, false};
  ++g_party.count;
}

void FillParty() {
  g_party.functions = PartyFunctions();
  g_party.count = 0;
  const bool guest = steam_lobby::InHostsLobby();
  AddMember(steam::PersonaName(), steam::MyId(), true, !guest);
  for (const auto& other : steam_lobby::OtherMembers()) {
    AddMember(other.name, other.id, false, guest && other.owner);
  }
}

// Pone nuestro grupo mientras dura una llamada de la pantalla.
class PartyInPlace {
 public:
  PartyInPlace() : original_(Global<void*>(kPartyRva)) {
    FillParty();
    Global<void*>(kPartyRva) = &g_party;
  }
  ~PartyInPlace() { Global<void*>(kPartyRva) = original_; }
  PartyInPlace(const PartyInPlace&) = delete;
  PartyInPlace& operator=(const PartyInPlace&) = delete;

 private:
  void* original_;
};

// --- Las opciones -------------------------------------------------------------------
void ShowDistrict() {
  for (int i = 0; i < kOptionCount; ++i) {
    Checked(i) = i == (g_allDistricts ? kAllDistrictsOption : District() - 1);
  }
  Checked(kPublicOption) = true;
}

void SaveDistrict() {
  g_allDistricts = Checked(kAllDistrictsOption);
  for (int i = 0; i < kDistricts; ++i) {
    if (Checked(i)) {
      SetDistrict(i + 1);
    }
  }
}

void StartGame() {
  if (steam_lobby::HostChaosStage() == steam_lobby::HostStage::Playing) {
    RequestJoin();  // Al entrar en nuestra partida pasamos a la del anfitrión.
  } else if (g_allDistricts) {
    std::random_device random;
    SetDistrict(static_cast<int>(random() % kDistricts) + 1);
  }
  log::Info("[Sala] El jugador empieza la partida en el distrito {}", District());
  g_startWhenClosed = true;
  g_closedToPlay = true;
  g_startDeadline = Clock::now() + kCloseTimeout;
  CallSlot(kCloseSlot);
}

// --- Lo que cambia en la pantalla ------------------------------------------------
void UpdateDetour(void* screen) {
  const PartyInPlace party;
  reinterpret_cast<ScreenFn>(g_base + kUpdateRva)(screen);
}

void ActivateDetour(void* screen) {
  log::Info("[Sala] Sala de Pelotón Caos abierta");
  ShowDistrict();
  const PartyInPlace party;
  reinterpret_cast<ScreenFn>(g_base + kActivateRva)(screen);
}

void CommandDetour(void* screen, uint32_t command, const Value* args, uint32_t count) {
  if (command == kSearch) {
    if (!g_startWhenClosed) {
      StartGame();
    }
    return;
  }
  if (command == kInvite) {
    steam_lobby::OpenInvite();
    return;
  }
  if (command == kLeaveParty) {
    log::Info("[Sala] El jugador deja el grupo");
    if (game::session::IsGuest(g_base)) {
      reinterpret_cast<void (*)()>(g_base + game::net::kGameNetLeaveRva)();  // También deja su partida.
    }
    steam_lobby::LeaveGroup();
    return;
  }
  const PartyInPlace party;
  const bool isToggle = command == kToggle && count > 0 && args && (args[0].type & Value::kTypeMask) == Value::kInt;
  if (isToggle && args[0].integer == kPublicOption) {
    // La sala de Steam siempre es para amigos: la opción vuelve a "pública".
    reinterpret_cast<ScreenFn>(g_base + kRefreshRva)(screen);
    return;
  }
  reinterpret_cast<game::scaleform::ProcessCommandFn>(g_base + kCommandRva)(screen, command, args, count);
  if (isToggle) {
    SaveDistrict();
  }
}

// Un invitado solo puede buscar si el anfitrión ya está jugando: entonces "buscar" es unirse.
// Quien espera en su propia partida no puede: group_wait lo lleva con el anfitrión.
bool CanSearch(void*) {
  if (steam_lobby::WaitingInOwnGame()) {
    return false;
  }
  return !steam_lobby::InHostsLobby() || steam_lobby::HostChaosStage() == steam_lobby::HostStage::Playing;
}

// En los DLC no hay misiones de Pelotón Caos que el mod pueda empezar.
bool NoDlcDistricts(int) { return false; }

bool SendOptionsDetour(void* screen, const char* function, const Value* args, uint32_t count, void* result, float delay,
                       int32_t repeats, bool* succeeded) {
  if (count == kSendOptionsArguments) {
    const_cast<Value*>(args)[kOfflineArgument].integer = 0;  // Es un sí o no que kRefresh acaba de escribir.
  }
  return reinterpret_cast<game::scaleform::CallScreenFn>(g_base + game::scaleform::kCallScreenRva)(
      screen, function, args, count, result, delay, repeats, succeeded);
}

int ScreenState() { return g_ready ? *reinterpret_cast<const int*>(Screen() + kStateOffset) : kClosed; }

// La pantalla usa una copia de su tabla con tres funciones nuestras. La original no se toca.
bool ReplaceFunctions() {
  auto** original = reinterpret_cast<void**>(g_base + kFunctionsRva);
  if (Global<void**>(kScreenRva) != original || original[kUpdateSlot] != reinterpret_cast<void*>(g_base + kUpdateRva) ||
      original[kActivateSlot] != reinterpret_cast<void*>(g_base + kActivateRva) ||
      original[kCommandSlot] != reinterpret_cast<void*>(g_base + kCommandRva)) {
    return false;
  }
  std::copy_n(original - 1, g_functions.size(), g_functions.begin());
  void** functions = g_functions.data() + 1;
  functions[kUpdateSlot] = reinterpret_cast<void*>(&UpdateDetour);
  functions[kActivateSlot] = reinterpret_cast<void*>(&ActivateDetour);
  functions[kCommandSlot] = reinterpret_cast<void*>(&CommandDetour);
  return memory::SafeWriteValue(g_base + kScreenRva, functions);
}

bool Redirect(uintptr_t call, uintptr_t target, const void* replacement) {
  return hook::RedirectCall(g_base + call, g_base + target, replacement) == hook::CallHookResult::Installed;
}

// Invitado: la sala sigue los pasos del anfitrión.
void FollowHost() {
  using steam_lobby::HostStage;
  if (ScreenState() != kActive || g_startWhenClosed || steam_lobby::WaitingInOwnGame() ||
      game::session::IsGuest(g_base)) {
    return;
  }
  const HostStage stage = steam_lobby::HostChaosStage();
  if (stage == HostStage::Playing && g_followHost) {
    log::Info("[Sala] El anfitrión ya está jugando; entro yo también");
    StartGame();
  } else if (stage != HostStage::Playing) {
    g_followHost = stage == HostStage::Lobby;
  }
}

// Mientras la sala está abierta, las teclas son para ella.
void KeepKeyboard() {
  if (ScreenState() != kActive) {
    return;
  }
  const auto& contexts = Global<InputContexts>(kInputContextsRva);
  const int count = std::clamp(contexts.top + 1, 0, static_cast<int>(contexts.stack.size()));
  const auto last = contexts.stack.begin() + count;
  const bool lost = std::find(contexts.stack.begin(), last, kLobbyContext) == last;
  if (lost || contexts.stack[static_cast<size_t>(std::max(count - 1, 0))] == kGameplayContext) {
    log::Info("[Sala] Otra pantalla se quedó con el teclado; se lo devuelvo a la sala");
    reinterpret_cast<void (*)(void*, int)>(g_base + kPushContextRva)(&Global<InputContexts>(kInputContextsRva), kLobbyContext);
  }
}

// La partida empieza cuando la sala terminó de cerrarse, para no dejar dos menús a medias.
void OnFrame() {
  if (ScreenState() == kActive && game::IsCurrentMode({g_base}, game::GameMode::Loading)) {
    log::Info("[Sala] Empieza una carga; cierro la sala");
    CallSlot(kCloseSlot);
  }
  KeepKeyboard();
  lobby_keys::Update(ScreenState() == kActive);
  FollowHost();
  if (!g_startWhenClosed || (IsOpen() && Clock::now() < g_startDeadline)) {
    return;
  }
  if (IsOpen()) {
    log::Warn("[Sala] La sala tarda en cerrarse; empiezo la partida de todos modos");
  }
  g_startWhenClosed = false;
  g_start();
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  lobby_keys::Init(exeBase);
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (g_ready) {
    return;
  }
  g_dlcPatched = g_dlcPatched || Redirect(kDlcCallRva, kDlcOwnedRva, reinterpret_cast<const void*>(&NoDlcDistricts));
  g_optionsPatched = g_optionsPatched || Redirect(kSendOptionsCallRva, game::scaleform::kCallScreenRva,
                                                  reinterpret_cast<const void*>(&SendOptionsDetour));
  for (size_t i = 0; i < kIsLeaderCallsRva.size(); ++i) {
    g_leaderPatched[i] =
        g_leaderPatched[i] || Redirect(kIsLeaderCallsRva[i], kIsLeaderRva, reinterpret_cast<const void*>(&CanSearch));
  }
  if (g_dlcPatched && g_optionsPatched && std::ranges::all_of(g_leaderPatched, std::identity{}) && ReplaceFunctions()) {
    g_ready = true;
    log::Info("[Sala] Sala original de Pelotón Caos lista");
  }
}

bool Ready() { return g_ready; }

void Open(void (*start)(), bool followHost) {
  g_start = start;
  g_followHost = followHost;
  g_closedToPlay = false;
  if (IsOpen()) {
    return;
  }
  Screen()[0x198] = 0;  // 1 = se abre desde una partida de Pelotón Caos y pregunta si quieres salir.
  CallSlot(kOpenSlot);
}

void Close() {
  if (ScreenState() == kActive) {
    CallSlot(kCloseSlot);
  }
}

bool IsOpen() { return ScreenState() > kClosed; }
bool ClosedToPlay() { return g_closedToPlay; }

}  // namespace so::chaos_lobby
