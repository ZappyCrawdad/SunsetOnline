#include "mod/mission_start_guard.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"

#include <array>
#include <chrono>
#include <cstddef>

namespace so::mission_start_guard {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr uintptr_t kGetGameTypeRva = 0x12AA140;
constexpr int kGameTypeChaosSquad = 1;
constexpr uintptr_t kSendSignalRva = 0x187B820;  // SendSignal(nombre, por red, texto)
using SendSignalFn = void (*)(uint32_t name, bool overNetwork, const char* text);

// Las misiones cuyo objetivo depende de una segunda señal.
struct MissionStart {
  const char* mission;
  uint32_t countdownOver;     // "0xc233cb0a::Start Mission"
  uint32_t objectiveOn;       // La señal que enciende el objetivo...
  const char* objectiveText;  // ...y su nombre, que es lo que viaja por la red.
  uint32_t missionOver;       // Ya no hace falta.
};
constexpr std::array kMissions{
    MissionStart{"Derribar las torretas", 0x73F18B5A, 0xAA83566F, "RS_A1_DESTROYBUNKER_START", 0xF426D3EF},
};
constexpr uint32_t kTeamWipe = 0x475D6EFB;  // "TEAM WIPE FAILURE"
// La presentación dura unos segundos. Repetir la señal no hace daño, pero
// dejamos margen para no adelantarnos.
constexpr auto kPresentationPatience = 30s;

// OnDamagedAction::HandleDamaged(acción, golpe): un objetivo de la misión recibió daño.
constexpr uintptr_t kObjectiveDamagedRva = 0x129BC70;
constexpr std::array<uint8_t, 10> kObjectiveDamagedExpected{
    0x48, 0x89, 0x5C, 0x24, 0x18,  // mov [rsp+0x18], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
using ObjectiveDamagedFn = void (*)(void* action, const void* hit);
constexpr size_t kHitTargetOffset = 0x0C;
constexpr size_t kHitAmountOffset = 0xD4;
constexpr size_t kHitHealthLeftOffset = 0x1B0;  // De 0 a 1.

constexpr auto kHitLogInterval = 2s;

uintptr_t g_exeBase = 0;
bool g_damagedHooked = false;
ObjectiveDamagedFn g_originalObjectiveDamaged = nullptr;

// Todo esto se usa solo en el hilo del juego.
const MissionStart* g_waiting = nullptr;
Clock::time_point g_waitingSince{};
uint32_t g_lastSignal = 0;
int g_repeats = 0;
Clock::time_point g_lastHitLog{};
uint32_t g_hits = 0;

bool InChaosSquad() { return reinterpret_cast<int (*)()>(g_exeBase + kGetGameTypeRva)() == kGameTypeChaosSquad; }

void LogSignal(uint32_t name, bool overNetwork, const char* text) {
  if (name == g_lastSignal) {
    ++g_repeats;
    return;
  }
  if (g_repeats > 0) {
    log::Info("[Misión] (la señal anterior se repitió {} veces)", g_repeats);
  }
  g_lastSignal = name;
  g_repeats = 0;
  log::Info("[Misión] Señal 0x{:08X} \"{}\"{}", name, text ? text : "", overNetwork ? " por red" : "");
}

void ObjectiveDamagedDetour(void* action, const void* hit) {
  if (InChaosSquad()) {
    ++g_hits;
    const auto now = Clock::now();
    if (now - g_lastHitLog >= kHitLogInterval) {
      const auto* bytes = static_cast<const uint8_t*>(hit);
      log::Info("[Misión] El objetivo 0x{:X} recibe daño: {:.1f} (vida {:.0f}%) | golpes desde el último aviso: {}",
                *reinterpret_cast<const uint32_t*>(bytes + kHitTargetOffset),
                *reinterpret_cast<const float*>(bytes + kHitAmountOffset),
                *reinterpret_cast<const float*>(bytes + kHitHealthLeftOffset) * 100.0f, g_hits);
      g_lastHitLog = now;
      g_hits = 0;
    }
  }
  g_originalObjectiveDamaged(action, hit);
}

void OnFrame() {
  if (!g_waiting || Clock::now() - g_waitingSince < kPresentationPatience) {
    return;
  }
  const MissionStart& mission = *g_waiting;
  g_waiting = nullptr;
  if (!chaos_session::Active()) {
    return;
  }
  log::Warn("[Misión] \"{}\": el objetivo sigue apagado; mando yo la señal que lo enciende", mission.mission);
  reinterpret_cast<SendSignalFn>(g_exeBase + kSendSignalRva)(mission.objectiveOn, true, mission.objectiveText);
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_damagedHooked) {
    g_damagedHooked = hook::Install("Misión", "daño a los objetivos", g_exeBase + kObjectiveDamagedRva,
                                    kObjectiveDamagedExpected, &ObjectiveDamagedDetour, &g_originalObjectiveDamaged);
  }
}

void OnSignal(uint32_t name, bool overNetwork, const char* text) {
  if (!InChaosSquad()) {
    return;
  }
  LogSignal(name, overNetwork, text);
  // Solo el anfitrión tiene la partida activa, y es quien manda sobre las misiones.
  for (const MissionStart& mission : kMissions) {
    if (name == mission.countdownOver && chaos_session::Active()) {
      g_waiting = &mission;
      g_waitingSince = Clock::now();
      log::Info("[Misión] \"{}\": terminó la cuenta regresiva; espero la señal del objetivo", mission.mission);
    } else if (g_waiting == &mission && (name == mission.objectiveOn || name == mission.missionOver)) {
      log::Info("[Misión] \"{}\": el objetivo {}", mission.mission, name == mission.objectiveOn ? "se encendió" : "terminó");
      g_waiting = nullptr;
    }
  }
  if (name == kTeamWipe) {
    g_waiting = nullptr;
  }
}

}  // namespace so::mission_start_guard
