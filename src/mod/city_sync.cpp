#include "mod/city_sync.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/steam_tunnel.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace so::city_sync {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// --- El juego ----------------------------------------------------------------------
struct Model {
  uint8_t unknown[0x72];
  uint16_t flags;
};
constexpr uint16_t kModelHidden = 0x20;

// Un objeto de la ciudad (un hueco de la tabla de actores).
struct Actor {
  Model* model;
  uint16_t flags;
  uint8_t unknown0[2];
  uint32_t index;       // Los 20 bits de abajo: su hueco en la tabla.
  uint16_t generation;  // Cambia cada vez que el hueco se vuelve a usar.
  uint8_t unknown1[0x90 - 0x12];
  uint32_t netId;
};
static_assert(offsetof(Actor, index) == 0x0C && offsetof(Actor, generation) == 0x10 && offsetof(Actor, netId) == 0x90);
constexpr uint16_t kActorOn = 1;
constexpr uint16_t kActorBusy = 0x1400;  // Lo están encendiendo, apagando o borrando.
constexpr uint32_t kNoNetId = 0xFFFFFFFF;

// Un paso de un guion. En +0x48 están sus datos (a qué objetos afecta).
struct ScriptStep {
  uint8_t unknown[0x48];
  void* data;
};

constexpr uintptr_t kRunScriptsRva = 0x17DFDE0;
constexpr std::array<uint8_t, 6> kRunScriptsExpected{0x40, 0x53, 0x48, 0x83, 0xEC, 0x20};
constexpr uintptr_t kTurnOnRva = 0x17F0030;
constexpr uintptr_t kTurnOffRva = 0x17F0580;
constexpr std::array<uint8_t, 7> kTurnExpected{0x48, 0x8B, 0xC4, 0x56, 0x57, 0x41, 0x56};
constexpr uintptr_t kDrawStepRva = 0x19D6930;  // "Enseñar / esconder objeto".
constexpr std::array<uint8_t, 10> kDrawStepExpected{0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20};
constexpr uintptr_t kDeleteStepRva = 0x27EDD0;  // "Borrar objetos".
constexpr std::array<uint8_t, 6> kDeleteStepExpected{0x40, 0x53, 0x48, 0x83, 0xEC, 0x30};

// Quien reparte al azar los coches y botes de la calle apaga los que no tocan desde aquí.
constexpr uintptr_t kStreetTurnOffReturnRva = 0x7B6C6D;

constexpr uintptr_t kShowModelRva = 0x1815CC0;
constexpr uintptr_t kHideModelRva = 0x1815C50;
constexpr uintptr_t kActorFromRefRva = 0x17EE710;
constexpr uintptr_t kFileIdRva = 0x17F0990;
constexpr uintptr_t kFindByFileIdRva = 0x12568B0;
constexpr uintptr_t kFileIdTableRva = 0x42790D8;
constexpr uintptr_t kIsMineRva = 0x17F0D80;
constexpr uintptr_t kStepActorRva = 0x17DFFC0;      // (datos, salida, nombre) -> ¿hay?
constexpr uintptr_t kStepActorListRva = 0x17E0040;  // (datos, salida, nombre) -> cuántos
constexpr uint32_t kDrawTargetName = 0x5D269A38;
constexpr uint32_t kDeleteTargetsName = 0x7817619B;
constexpr uintptr_t kSendToActorsRva = 0x1184660;
constexpr uintptr_t kDeleteMessageRva = 0x39CD478;
constexpr uintptr_t kLoaderStepRva = 0x3ADEF80 + 0x1833C;
constexpr int kCityLoaded = 19;
constexpr uintptr_t kGetGameTypeRva = 0x12AA140;
constexpr int kGameTypeChaosSquad = 1;

// --- Los mensajes ------------------------------------------------------------------
constexpr uint8_t kTopic = 8;  // Tema de los mensajes del mod (ver steam_tunnel).
enum class Kind : uint8_t { Changes = 1, AskAll = 2, NewCity = 3 };

// Qué sabemos de un objeto. Son banderas: puede haber varias a la vez.
constexpr uint8_t kKnowOn = 1;
constexpr uint8_t kKnowShown = 2;
constexpr uint8_t kGone = 4;
constexpr uint8_t kForget = 8;  // Ya no hay que tocarlo.

#pragma pack(push, 1)
struct Change {
  uint64_t fileId;
  uint8_t what;
  uint8_t on;
  uint8_t shown;
};
#pragma pack(pop)
static_assert(sizeof(Change) == 11);

constexpr size_t kMaxObjects = 20000;
constexpr size_t kChangesPerMessage = 5000;
constexpr auto kHostInterval = 100ms;
constexpr auto kReloadCheckInterval = 1s;
constexpr auto kGoneSettles = 1500ms;  // Lo que tarda el juego en borrar un objeto.
constexpr auto kGuestInterval = 200ms;
constexpr auto kAskInterval = 4s;
constexpr auto kReportInterval = 10s;
constexpr int kMaxFixes = 12;  // Si algo del juego insiste en cambiarlo, lo dejamos.

// --- Estado ------------------------------------------------------------------------
struct HostObject {
  uint32_t ref = 0;
  uint8_t known = 0;
  uint8_t unsent = 0;
  bool on = false;
  bool shown = false;
  bool street = false;
  Clock::time_point changedAt{};
};

struct GuestObject {
  uint32_t ref = 0;
  Change want{};
  int fixes = 0;
};

uintptr_t g_base = 0;
void (*g_runScripts)(void*) = nullptr;
void (*g_turnOn)(Actor*) = nullptr;
void (*g_turnOff)(Actor*) = nullptr;
void (*g_drawStep)(ScriptStep*, uint32_t, uint32_t) = nullptr;
void (*g_deleteStep)(ScriptStep*, uint32_t, uint32_t) = nullptr;
std::array<bool, 5> g_tried{};  // Un desvío cada uno; true = no hay que volver a intentarlo.
bool g_ready = false;

thread_local int t_scriptDepth = 0;  // > 0 mientras se ejecuta un guion.
std::atomic<bool> g_listening{true};  // Falso en la partida de otro.
std::atomic<bool> g_someoneAsked{false};

std::mutex g_hostMutex;
std::unordered_map<uint64_t, HostObject> g_hostObjects;

std::mutex g_inboxMutex;  // Los mensajes llegan desde el hilo del túnel.
std::vector<std::vector<uint8_t>> g_inbox;

// Lo demás solo se usa en el hilo del juego.
std::unordered_map<uint64_t, GuestObject> g_guestObjects;
bool g_wasGuest = false;
bool g_cityWasLoaded = false;
bool g_answered = false;
int g_changed = 0;
int g_reported = 0;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_base + rva);
}

uint32_t RefOf(const Actor* a) { return ((a->generation & 0x7FFU) << 20) | (a->index & 0xFFFFF); }
uint64_t FileIdOf(Actor* a) { return GameFunction<uint64_t (*)(Actor*)>(kFileIdRva)(a); }
bool IsOn(const Actor* a) { return a->flags & kActorOn; }
bool IsShown(const Actor* a) { return !(a->model->flags & kModelHidden); }
bool GameSharesIt(const Actor* a) { return a->netId != kNoNetId; }
bool IsCityLoaded() { return *reinterpret_cast<const int32_t*>(g_base + kLoaderStepRva) == kCityLoaded; }

bool IsChaosSquad() { return GameFunction<int (*)()>(kGetGameTypeRva)() == kGameTypeChaosSquad; }

Actor* FindByRef(uint32_t ref) {
  return ref ? GameFunction<Actor* (*)(const uint32_t*)>(kActorFromRefRva)(&ref) : nullptr;
}

Actor* FindByFileId(uint64_t fileId) {
  Actor** found =
      GameFunction<Actor** (*)(uintptr_t, uint64_t)>(kFindByFileIdRva)(g_base + kFileIdTableRva, fileId);
  return found ? *found : nullptr;
}

// El objeto, si sigue siendo el mismo (el hueco se pudo reutilizar para otro).
Actor* FindSame(uint32_t ref, uint64_t fileId) {
  Actor* a = FindByRef(ref);
  return a && FileIdOf(a) == fileId ? a : nullptr;
}

// Los objetos creados durante la partida no vienen en los archivos de la ciudad.
bool ComesFromFiles(uint64_t fileId) {
  const auto kind = fileId >> 48;
  return kind != 0 && kind != 0xF;
}

// --- Anfitrión: apuntar lo que cambian los guiones ----------------------------------
void Note(Actor* a, uint8_t what, bool street = false) {
  if (!a || !a->model) {
    return;
  }
  const uint64_t fileId = FileIdOf(a);
  if (!ComesFromFiles(fileId)) {
    return;
  }
  std::lock_guard lock(g_hostMutex);
  if (g_hostObjects.size() >= kMaxObjects) {
    return;
  }
  const auto [it, isNew] = g_hostObjects.try_emplace(fileId);
  HostObject& o = it->second;
  o.ref = RefOf(a);
  o.known |= what;
  o.unsent |= what;
  o.on = IsOn(a);
  o.shown = IsShown(a);
  o.street = street && (isNew || o.street);
  o.changedAt = Clock::now();
}

void RunScriptsDetour(void* queue) {
  ++t_scriptDepth;
  g_runScripts(queue);
  --t_scriptDepth;
}

void TurnOnDetour(Actor* a) {
  g_turnOn(a);
  if (t_scriptDepth > 0 && g_listening) {
    Note(a, kKnowOn);
  }
}

void TurnOffDetour(Actor* a) {
  const bool street = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == g_base + kStreetTurnOffReturnRva;
  g_turnOff(a);
  if ((street || t_scriptDepth > 0) && g_listening) {
    Note(a, kKnowOn, street);
  }
}

void DrawStepDetour(ScriptStep* step, uint32_t message, uint32_t from) {
  g_drawStep(step, message, from);
  uint32_t ref = 0;
  if (g_listening &&
      GameFunction<bool (*)(void*, uint32_t*, uint32_t)>(kStepActorRva)(step->data, &ref, kDrawTargetName)) {
    Note(FindByRef(ref), kKnowShown);
  }
}

void DeleteStepDetour(ScriptStep* step, uint32_t message, uint32_t from) {
  if (g_listening) {
    uint32_t* refs = nullptr;
    const int count =
        GameFunction<int (*)(void*, uint32_t**, uint32_t)>(kStepActorListRva)(step->data, &refs, kDeleteTargetsName);
    for (int i = 0; refs && i < count; ++i) {
      Actor* a = FindByRef(refs[i]);
      if (a && !GameSharesIt(a)) {  // Los compartidos ya desaparecen solos en todas las PCs.
        Note(a, kGone);
      }
    }
  }
  g_deleteStep(step, message, from);
}

// --- Anfitrión: contarlo ------------------------------------------------------------
void Send(Kind kind, const Change* changes = nullptr, size_t count = 0) {
  std::vector<uint8_t> message(1 + count * sizeof(Change));
  message[0] = static_cast<uint8_t>(kind);
  if (count > 0) {
    std::memcpy(message.data() + 1, changes, count * sizeof(Change));
  }
  steam_tunnel::SendToAll(kTopic, message.data(), message.size());
}

// Mira cómo está un objeto ahora. Devuelve qué hay que contar de él (0 = nada).
uint8_t Refresh(uint64_t fileId, HostObject& o, bool everything, bool checkReloads, Clock::time_point now) {
  if (o.known & kGone) {
    if (checkReloads && now - o.changedAt > kGoneSettles && FindByFileId(fileId)) {
      return kForget;  // Volvió a aparecer: esa parte de la ciudad se cargó otra vez.
    }
    return everything || (o.unsent & kGone) ? kGone : 0;
  }
  Actor* a = FindSame(o.ref, fileId);
  if (!a && o.street) {
    return kForget;  // La próxima vez se reparte de nuevo.
  }
  if (!a && checkReloads && (a = FindByFileId(fileId)) != nullptr) {
    o.ref = RefOf(a);
  }
  if (a && a->model && !(a->flags & kActorBusy)) {
    if (o.on != IsOn(a)) {
      o.on = !o.on;
      o.unsent |= kKnowOn;
    }
    if (IsOn(a) && o.shown != IsShown(a)) {
      o.shown = !o.shown;
      o.unsent |= kKnowShown;
    }
  }
  return static_cast<uint8_t>(everything ? o.known : o.unsent & o.known);
}

void HostFrame(Clock::time_point now) {
  static Clock::time_point nextRun{};
  static Clock::time_point nextReloadCheck{};
  if (now < nextRun) {
    return;
  }
  nextRun = now + kHostInterval;
  const bool checkReloads = now >= nextReloadCheck;
  if (checkReloads) {
    nextReloadCheck = now + kReloadCheckInterval;
  }

  const bool everything = g_someoneAsked.exchange(false);
  std::vector<Change> changes;
  {
    std::lock_guard lock(g_hostMutex);
    for (auto it = g_hostObjects.begin(); it != g_hostObjects.end();) {
      HostObject& o = it->second;
      const uint8_t what = Refresh(it->first, o, everything, checkReloads, now);
      o.unsent = 0;
      if (what != 0) {
        changes.push_back({it->first, what, o.on, o.shown});
      }
      it = what == kForget ? g_hostObjects.erase(it) : std::next(it);
    }
  }
  if (IsChaosSquad()) {
    return;
  }
  for (size_t i = 0; i < changes.size(); i += kChangesPerMessage) {
    Send(Kind::Changes, &changes[i], std::min(kChangesPerMessage, changes.size() - i));
  }
  if (everything) {
    if (changes.empty()) {
      Send(Kind::Changes);  // "Te oí, pero no hay nada cambiado".
    }
    log::Info("[Ciudad] Un invitado preguntó: le conté {} objetos cambiados", changes.size());
  }
}

// --- Invitado -----------------------------------------------------------------------
void OnMessage(uint64_t, const uint8_t* data, size_t size) {
  if (size == 0) {
    return;
  }
  if (static_cast<Kind>(data[0]) == Kind::AskAll) {
    g_someoneAsked = true;
    return;
  }
  if (g_listening) {
    return;  // No estoy en la partida de otro.
  }
  std::lock_guard lock(g_inboxMutex);
  g_inbox.emplace_back(data, data + size);
}

void TakeChanges(const std::vector<uint8_t>& message) {
  for (size_t at = 1; at + sizeof(Change) <= message.size(); at += sizeof(Change)) {
    Change change;
    std::memcpy(&change, message.data() + at, sizeof(change));
    if (change.what & kForget) {
      g_guestObjects.erase(change.fileId);
      continue;
    }
    if (g_guestObjects.size() >= kMaxObjects && !g_guestObjects.contains(change.fileId)) {
      continue;
    }
    GuestObject& o = g_guestObjects[change.fileId];
    change.what |= o.want.what;
    o.want = change;
    o.fixes = 0;
  }
}

void ReadInbox() {
  std::vector<std::vector<uint8_t>> messages;
  {
    std::lock_guard lock(g_inboxMutex);
    messages.swap(g_inbox);
  }
  for (const auto& message : messages) {
    if (static_cast<Kind>(message[0]) == Kind::NewCity) {
      g_guestObjects.clear();
    } else if (static_cast<Kind>(message[0]) == Kind::Changes) {
      g_answered = true;
      TakeChanges(message);
    }
  }
}

// Deja mi copia del objeto como la tiene el anfitrión.
void Match(uint64_t fileId, GuestObject& o) {
  Actor* a = FindSame(o.ref, fileId);
  if (!a) {
    a = FindByFileId(fileId);
    o.ref = a ? RefOf(a) : 0;
    o.fixes = 0;
  }
  if (!a || !a->model || (a->flags & kActorBusy) || o.fixes >= kMaxFixes) {
    return;
  }
  const auto fixed = [&o] {
    ++o.fixes;
    ++g_changed;
  };
  if (o.want.what & kGone) {
    if (!GameSharesIt(a)) {
      uint32_t ref = RefOf(a);
      GameFunction<void (*)(int, uint64_t, uint32_t*, int, void*, int)>(kSendToActorsRva)(
          1, *reinterpret_cast<const uint64_t*>(g_base + kDeleteMessageRva), &ref, 1, nullptr, 0);
      fixed();
    }
    return;
  }
  if (GameSharesIt(a) && GameFunction<bool (*)(Actor*)>(kIsMineRva)(a)) {
    return;  // Es mío: aquí mando yo.
  }
  const bool on = o.want.on != 0;
  if ((o.want.what & kKnowOn) && on != IsOn(a)) {
    (on ? g_turnOn : g_turnOff)(a);
    fixed();
    return;
  }
  const bool shown = o.want.shown != 0;
  if (IsOn(a) && (o.want.what & kKnowShown) && shown != IsShown(a)) {
    GameFunction<void (*)(Model*)>(shown ? kShowModelRva : kHideModelRva)(a->model);
    fixed();
  }
}

void GuestFrame(Clock::time_point now) {
  static Clock::time_point nextAsk{};
  static Clock::time_point nextMatch{};
  static Clock::time_point nextReport{};
  ReadInbox();
  if (IsChaosSquad()) {
    return;
  }
  if (!g_answered && now >= nextAsk) {
    nextAsk = now + kAskInterval;
    Send(Kind::AskAll);
  }
  if (now < nextMatch || !IsCityLoaded()) {
    return;
  }
  nextMatch = now + kGuestInterval;
  for (auto& [fileId, object] : g_guestObjects) {
    Match(fileId, object);
  }
  if (g_changed != g_reported && now >= nextReport) {
    nextReport = now + kReportInterval;
    g_reported = g_changed;
    log::Info("[Ciudad] Igualé la ciudad con la del anfitrión: {} cambios ({} objetos en la lista)", g_changed,
              g_guestObjects.size());
  }
}

// --- Los dos ------------------------------------------------------------------------
void ForgetEverything() {
  {
    std::lock_guard lock(g_hostMutex);
    g_hostObjects.clear();
  }
  {
    std::lock_guard lock(g_inboxMutex);
    g_inbox.clear();
  }
  g_guestObjects.clear();
  g_answered = false;
}

void OnFrame() {
  if (!g_ready) {
    return;
  }
  const bool guest = game::session::IsGuest(g_base);
  if (guest != g_wasGuest) {
    g_wasGuest = guest;
    g_listening = !guest;
    ForgetEverything();
  }
  const bool loaded = IsCityLoaded();
  const bool leftCity = g_cityWasLoaded && !loaded;
  g_cityWasLoaded = loaded;
  const auto now = Clock::now();
  if (guest) {
    GuestFrame(now);
    return;
  }
  if (leftCity) {  // La ciudad se va a cargar de nuevo: lo apuntado ya no vale.
    ForgetEverything();
    Send(Kind::NewCity);
  }
  HostFrame(now);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  steam_tunnel::OnMessage(kTopic, &OnMessage);
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (g_ready) {
    return;
  }
  const auto install = [](size_t i, const char* name, uintptr_t rva, const auto& expected, auto detour, auto* original) {
    g_tried[i] = g_tried[i] || hook::Install("Ciudad", name, g_base + rva, expected, detour, original);
  };
  install(0, "ejecutar guiones", kRunScriptsRva, kRunScriptsExpected, &RunScriptsDetour, &g_runScripts);
  install(1, "encender objeto", kTurnOnRva, kTurnExpected, &TurnOnDetour, &g_turnOn);
  install(2, "apagar objeto", kTurnOffRva, kTurnExpected, &TurnOffDetour, &g_turnOff);
  install(3, "enseñar objeto", kDrawStepRva, kDrawStepExpected, &DrawStepDetour, &g_drawStep);
  install(4, "borrar objetos", kDeleteStepRva, kDeleteStepExpected, &DeleteStepDetour, &g_deleteStep);
  g_ready = g_runScripts && g_turnOn && g_turnOff && g_drawStep && g_deleteStep;
}

}  // namespace so::city_sync
