#include "mod/mission_limits.hpp"

#include "core/call_hook.hpp"
#include "core/hook_installer.hpp"
#include "core/log.hpp"

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <span>
#include <vector>

namespace so::mission_limits {
namespace {

// MissionObjectiveBoundry: cada misión marca hasta dónde se puede alejar uno de su objetivo. En cada
// revisión pide la lista de jugadores y, si UNO está lejos, da el aviso o el fracaso para todos.
// Le damos una lista con uno solo, el que está mejor situado: fracasa cuando ya no queda nadie cerca.
constexpr uintptr_t kCheckRva = 0x316830;  // (límite)
constexpr std::array<uint8_t, 14> kCheckExpected{
    0x48, 0x8B, 0xC4,        // mov rax, rsp
    0x48, 0x89, 0x48, 0x08,  // mov [rax+8], rcx
    0x53, 0x55, 0x57,        // push rbx / rbp / rdi
    0x41, 0x54, 0x41, 0x57,  // push r12 / r15
};
using CheckFn = void (*)(const uint8_t* limit);
constexpr size_t kObjectiveOffset = 0x50;  // El personaje del que no hay que alejarse, si lo hay.
constexpr size_t kAreasOffset = 0x64;      // Las zonas de las que no hay que salir, si las hay.

constexpr uintptr_t kGetHeroesCallRva = 0x31688E;
constexpr uintptr_t kGetHeroesRva = 0x4902C0;
struct Heroes {
  std::array<void*, 16> list;
  uint8_t count;
};
using GetHeroesFn = Heroes* (*)(void* system, bool everyone);

constexpr uintptr_t kPositionRva = 0x17ECF30;   // (jugador) -> float[3]
constexpr uintptr_t kResolveRva = 0x17EE710;    // (número*) -> actor**, o nullptr
constexpr uintptr_t kFindListRva = 0x17EF010;   // (número*) -> lista, o nullptr
constexpr uintptr_t kIsInsideRva = 0x18118D0;   // (zona, posición)
constexpr size_t kActorPositionOffset = 0x30;
constexpr size_t kActorKindOffset = 0x70;
constexpr uint16_t kAreaKind = 2;

struct HandleList {
  const uint32_t* handles;
  uint8_t unknown[0x10];
  uint16_t count;
};
static_assert(offsetof(HandleList, count) == 0x18);

// Qué tan bien situado está un jugador. El menor es el mejor.
struct Place {
  bool outside;
  float distance;  // Al cuadrado.
  auto operator<=>(const Place&) const = default;
};

uintptr_t g_base = 0;
bool g_checkHooked = false;
bool g_heroesHooked = false;
CheckFn g_check = nullptr;
// Solo en el hilo del juego.
const uint8_t* g_limit = nullptr;   // El que se está revisando ahora.
std::vector<const uint8_t*> g_logged;  // Los que ya salieron en el registro.

template <class Fn>
Fn Game(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_base + rva);
}

const uint8_t* ActorOf(const uint32_t* handle) {
  const auto* const* actor = Game<const uint8_t* const* (*)(const uint32_t*)>(kResolveRva)(handle);
  return actor ? *actor : nullptr;
}

std::span<const uint32_t> Areas() {
  const auto* list = Game<const HandleList* (*)(const uint8_t*)>(kFindListRva)(g_limit + kAreasOffset);
  return list ? std::span(list->handles, list->count) : std::span<const uint32_t>{};
}

bool IsInside(std::span<const uint32_t> areas, const float* position) {
  return std::ranges::any_of(areas, [&](const uint32_t& handle) {
    const uint8_t* area = ActorOf(&handle);
    return area && *reinterpret_cast<const uint16_t*>(area + kActorKindOffset) == kAreaKind &&
           Game<bool (*)(const uint8_t*, const float*)>(kIsInsideRva)(area, position);
  });
}

float SquaredDistance(const float* a, const float* b) {
  const float x = a[0] - b[0];
  const float y = a[1] - b[1];
  const float z = a[2] - b[2];
  return x * x + y * y + z * z;
}

Heroes* GetHeroes(void* system, bool everyone) {
  Heroes* heroes = Game<GetHeroesFn>(kGetHeroesRva)(system, everyone);
  if (!g_limit || !heroes || heroes->count < 2) {
    return heroes;
  }
  const uint8_t* objective = ActorOf(reinterpret_cast<const uint32_t*>(g_limit + kObjectiveOffset));
  const auto areas = Areas();
  const auto placeOf = [&](void* hero) {
    const float* position = Game<const float* (*)(void*)>(kPositionRva)(hero);
    return Place{!areas.empty() && !IsInside(areas, position),
                 objective ? SquaredDistance(position, reinterpret_cast<const float*>(objective + kActorPositionOffset)) : 0.0F};
  };
  static Heroes best;
  best.list[0] = *std::ranges::min_element(std::span(heroes->list).first(heroes->count), {}, placeOf);
  best.count = 1;
  if (std::ranges::find(g_logged, g_limit) == g_logged.end()) {
    g_logged.push_back(g_limit);
    log::Info("[Límites] La misión no deja alejarse de su objetivo: de {} jugadores solo cuenta el más cercano", heroes->count);
  }
  return &best;
}

void CheckDetour(const uint8_t* limit) {
  g_limit = limit;
  g_check(limit);
  g_limit = nullptr;
}

}  // namespace

void Init(uintptr_t exeBase) { g_base = exeBase; }

void Tick() {
  if (!g_checkHooked) {
    g_checkHooked = hook::Install("Límites", "hasta dónde puede alejarse un jugador", g_base + kCheckRva, kCheckExpected,
                                  &CheckDetour, &g_check);
  }
  if (!g_heroesHooked) {
    const auto result = hook::RedirectCall(g_base + kGetHeroesCallRva, g_base + kGetHeroesRva,
                                           reinterpret_cast<const void*>(&GetHeroes));
    g_heroesHooked = result != hook::CallHookResult::NotReady;
    if (result == hook::CallHookResult::Failed) {
      log::Error("[Límites] No pude cambiar a quién se mide; alejarse seguirá haciendo fracasar la misión");
    }
  }
}

}  // namespace so::mission_limits
