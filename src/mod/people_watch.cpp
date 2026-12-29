#include "mod/people_watch.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/actors.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/guest_world.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <unordered_map>

namespace so::people_watch {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace actors = game::actors;
using actors::Actor;

// Llegan noticias de algo compartido: (papel, encabezado, ...). Lo primero del encabezado es su número de red.
constexpr uintptr_t kStateRva = 0x18577D0;
constexpr std::array<uint8_t, 16> kStateExpected{
    0x48, 0x89, 0x5C, 0x24, 0x18,  // mov [rsp+0x18], rbx
    0x55, 0x56, 0x41, 0x56,        // push rbp / rsi / r14
    0x48, 0x83, 0xEC, 0x30,        // sub rsp, 0x30
    0x8B, 0xD9, 0x4D,              // mov ebx, ecx / ...
};
using StateFn = void (*)(uint32_t, const uint32_t*, void*, void*);
constexpr uintptr_t kFindSharedRva = 0x1856290;

// Quita lo compartido a un objeto, justo antes de borrarlo. Quién la llama dice el motivo.
constexpr uintptr_t kUnshareRva = 0x17F03E0;
constexpr std::array<uint8_t, 13> kUnshareExpected{
    0x40, 0x53,                                // push rbx
    0x48, 0x83, 0xEC, 0x20,                    // sub rsp, 0x20
    0x48, 0x8D, 0x99, 0x90, 0x00, 0x00, 0x00,  // lea rbx, [rcx+0x90]
};
using UnshareFn = void (*)(Actor*);
constexpr uintptr_t kFromHostReturnRva = 0x1858230;
constexpr uintptr_t kZoneLeftReturnRva = 0x1256803;

// Crea la copia de algo del anfitrión: (sistema, ficha, paso, datos, tamaño). Una para lo que
// tiene su propio archivo y otra para lo que crea una función del juego.
constexpr uintptr_t kCreateFromFileRva = 0x1257340;
constexpr std::array<uint8_t, 14> kCreateFromFileExpected{
    0x40, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,  // push rdi / r12 / r13 / r14 / r15
    0x48, 0x83, 0xEC, 0x30,                                      // sub rsp, 0x30
};
constexpr uintptr_t kCreateFromCodeRva = 0x1257510;
constexpr std::array<uint8_t, 10> kCreateFromCodeExpected{
    0x40, 0x57, 0x41, 0x56, 0x41, 0x57,  // push rdi / r14 / r15
    0x48, 0x83, 0xEC, 0x30,              // sub rsp, 0x30
};
using CreateFn = void (*)(void* system, uint8_t* record, int step, const uint8_t* data, uint32_t size);
constexpr size_t kRecordNumberOffset = 0x114;
constexpr size_t kRecordTurnOffset = 0x11D;

constexpr size_t kActorNameOffset = 0x98;
constexpr size_t kActorNameSize = 64;

constexpr uint32_t kNumberMask = 0x3FFFFF;  // El hueco (14 bits) y cuántas veces se ha usado (8 bits).
constexpr auto kReportInterval = 10s;
constexpr auto kMissingAfter = 2s;     // Menos que esto es normal: el aviso y el borrado se cruzan.
constexpr auto kStillMissing = 3s;     // Sin noticias en este tiempo, el anfitrión también lo quitó.
constexpr float kNear = 80.0F;         // Metros. Solo interesa lo que el jugador podía ver.
constexpr size_t kMaxRemembered = 4096;
constexpr int kMaxLogsPerReport = 15;  // En una pelea se quitan muchos enemigos vencidos.

// A quién sigue la ciudad al cargarse: 0 = a tu personaje, 1 = a otro, 2 = a un lugar fijo.
constexpr uintptr_t kGetNetGameRva = 0x12A3230;
constexpr size_t kFocusModeOffset = 0x610;

struct Missing {
  Clock::time_point first;
  Clock::time_point last;
  bool reported = false;
};
struct Counts {
  int created = 0;
  int failed = 0;
  int byHost = 0;
  int byZone = 0;
  int other = 0;
};

uintptr_t g_base = 0;
std::array<bool, 4> g_tried{};
StateFn g_state = nullptr;
UnshareFn g_unshare = nullptr;
CreateFn g_createFromFile = nullptr;
CreateFn g_createFromCode = nullptr;

// Todo esto se usa solo en el hilo del juego.
bool g_watching = false;
std::unordered_map<uint32_t, Missing> g_missing;
std::unordered_map<uint32_t, std::string> g_story;  // Lo último que pasó aquí con cada número de red.
Counts g_counts;
int g_logs = 0;
Clock::time_point g_nextReport{};

std::string NameOf(const Actor* a) {
  char name[kActorNameSize]{};
  const auto text = memory::SafeRead<uintptr_t>(reinterpret_cast<uintptr_t>(a) + kActorNameOffset).value_or(0);
  if (text == 0 || !memory::SafeCopy(text, name, sizeof(name) - 1) || name[0] == '\0') {
    return "sin nombre";
  }
  return name;
}

float Distance(const float* a, const float* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

std::string DistanceText(const float* place, const std::optional<guest_world::Position>& from) {
  return from ? std::format("{:.0f} m", Distance(place, from->data())) : "?";
}

void Remember(uint32_t number, std::string what) {
  if (g_story.size() >= kMaxRemembered) {
    g_story.clear();
  }
  g_story[number & kNumberMask] = std::move(what);
}

bool CanLog() { return g_logs < kMaxLogsPerReport && ++g_logs > 0; }

void StateDetour(uint32_t role, const uint32_t* header, void* a, void* b) {
  if (g_watching && header) {
    uint32_t number = *header;
    const bool here = reinterpret_cast<void* (*)(uint32_t*)>(g_base + kFindSharedRva)(&number) != nullptr;
    number &= kNumberMask;
    if (here) {
      g_missing.erase(number);
    } else if (g_missing.size() < kMaxRemembered) {
      const auto now = Clock::now();
      g_missing.try_emplace(number, Missing{now, now}).first->second.last = now;
    }
  }
  g_state(role, header, a, b);
}

void NoteRemoval(const Actor* a, uintptr_t returnRva) {
  const bool byHost = returnRva == kFromHostReturnRva;
  const bool byZone = returnRva == kZoneLeftReturnRva;
  ++(byHost ? g_counts.byHost : byZone ? g_counts.byZone : g_counts.other);
  if (!a->model) {
    return;
  }
  const float* place = actors::PositionOf(a);
  const auto me = guest_world::MyPosition();
  const std::string reason = byHost   ? "lo pidió el anfitrión"
                             : byZone ? "esta PC descargó su zona de la ciudad"
                                      : std::format("desde +0x{:X}", returnRva);
  const auto text = std::format("{} en ({:.0f}, {:.0f}, {:.0f}), a {} de mí y a {} del anfitrión: {}", NameOf(a), place[0],
                                place[1], place[2], DistanceText(place, me),
                                DistanceText(place, guest_world::HostPosition()), reason);
  Remember(a->netId, "se quitó " + text);
  if (me && Distance(place, me->data()) < kNear && CanLog()) {
    log::Info("[Personas] Se quitó {}", text);
  }
}

void UnshareDetour(Actor* a) {
  const auto returnRva = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - g_base;
  if (g_watching && a && actors::IsShared(a)) {
    NoteRemoval(a, returnRva);
  }
  g_unshare(a);
}

void Create(CreateFn original, const char* how, void* system, uint8_t* record, int step, const uint8_t* data, uint32_t size) {
  // El juego consume los datos: el tipo se lee antes.
  const int kind = g_watching && step == 0 && data ? data[0] : -1;
  original(system, record, step, data, size);
  if (kind < 0 || !record) {
    return;
  }
  const uint32_t number = *reinterpret_cast<const uint16_t*>(record + kRecordNumberOffset) |
                          static_cast<uint32_t>(record[kRecordTurnOffset]) << 14;
  if (actors::FindByRef(g_base, *reinterpret_cast<const uint32_t*>(record))) {
    ++g_counts.created;
    g_story.erase(number & kNumberMask);
    return;
  }
  ++g_counts.failed;
  Remember(number, std::format("no se pudo crear ({}, tipo {})", how, kind));
  if (CanLog()) {
    log::Warn("[Personas] No pude crear algo del anfitrión ({}, tipo {}, {} bytes)", how, kind, size);
  }
}

void CreateFromFileDetour(void* system, uint8_t* record, int step, const uint8_t* data, uint32_t size) {
  Create(g_createFromFile, "de archivo", system, record, step, data, size);
}

void CreateFromCodeDetour(void* system, uint8_t* record, int step, const uint8_t* data, uint32_t size) {
  Create(g_createFromCode, "de código", system, record, step, data, size);
}

int FocusMode() {
  const auto* netGame = reinterpret_cast<uint8_t* (*)()>(g_base + kGetNetGameRva)();
  return netGame ? netGame[kFocusModeOffset] : -1;
}

void ReportMissing(Clock::time_point now) {
  g_logs = 0;
  int missing = 0;
  for (auto it = g_missing.begin(); it != g_missing.end();) {
    Missing& m = it->second;
    if (now - m.last > kStillMissing) {
      it = g_missing.erase(it);
      continue;
    }
    if (m.last - m.first > kMissingAfter) {
      ++missing;
      if (!m.reported && CanLog()) {
        m.reported = true;
        const auto story = g_story.find(it->first);
        log::Warn("[Personas] El anfitrión sigue mandando noticias de 0x{:X} y aquí no está: {}", it->first,
                  story != g_story.end() ? story->second : "nunca me pidió crearlo");
      }
    }
    ++it;
  }
  if (missing > 0 || g_counts.created + g_counts.failed + g_counts.byHost + g_counts.byZone + g_counts.other > 0) {
    log::Info("[Personas] En {} s: {} creados, {} sin poder crear | quitados: {} por el anfitrión, {} por zona, {} otros | "
              "faltan aquí: {} | la ciudad sigue a: {}",
              kReportInterval.count(), g_counts.created, g_counts.failed, g_counts.byHost, g_counts.byZone, g_counts.other,
              missing, FocusMode());
  }
  g_counts = {};
}

void OnFrame() {
  const bool watching = game::session::IsGuest(g_base);
  if (watching != g_watching) {
    g_watching = watching;
    g_missing.clear();
    g_story.clear();
    g_counts = {};
  }
  const auto now = Clock::now();
  if (g_watching && now >= g_nextReport) {
    g_nextReport = now + kReportInterval;
    ReportMissing(now);
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  const auto install = [](size_t i, const char* name, uintptr_t rva, const auto& expected, auto detour, auto* original) {
    g_tried[i] = g_tried[i] || hook::Install("Personas", name, g_base + rva, expected, detour, original);
  };
  install(0, "noticias del anfitrión", kStateRva, kStateExpected, &StateDetour, &g_state);
  install(1, "quitar lo compartido", kUnshareRva, kUnshareExpected, &UnshareDetour, &g_unshare);
  install(2, "crear de archivo", kCreateFromFileRva, kCreateFromFileExpected, &CreateFromFileDetour, &g_createFromFile);
  install(3, "crear de código", kCreateFromCodeRva, kCreateFromCodeExpected, &CreateFromCodeDetour, &g_createFromCode);
}

}  // namespace so::people_watch
