#include "mod/wardrobe_watch.hpp"

#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/actors.hpp"
#include "game/component.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"

#include <chrono>
#include <format>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace so::wardrobe_watch {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace actors = game::actors;
using actors::Actor;

constexpr uintptr_t kGarmentTypeRva = 0x3AFC220;  // SunsetVanityItem: una prenda.
constexpr size_t kGarmentWardrobeOffset = 0xC8;   // El inventario que la lleva puesta, o nullptr.
constexpr size_t kGarmentConfigOffset = 0x118;    // Qué prenda es (hash del nombre de su archivo).
constexpr size_t kWardrobeOwnerOffset = 0x50;     // Referencia al personaje.

constexpr auto kInterval = 5s;  // Descanso entre una vuelta y la siguiente.

uintptr_t g_base = 0;
Clock::time_point g_next{};
actors::SlowScan g_scan;

// Lo que se va juntando en la vuelta actual.
struct Found {
  std::vector<uint32_t> allies;
  std::unordered_map<uint32_t, std::string> clothes;  // Por personaje.
  int loose = 0;                                      // Prendas que nadie lleva.
};
Found g_found;
std::unordered_map<uint32_t, std::string> g_lastSeen;  // Por aliado, para escribir solo los cambios.
int g_lastLoose = 0;

template <class T>
T Field(const void* object, size_t offset) {
  return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

std::string DescribeGarment(const void* garment, const Actor& a) {
  const char* state = !a.model ? "SIN MODELO" : !actors::IsOn(&a) ? "apagada" : actors::IsShown(&a) ? "bien" : "oculta";
  return std::format(" 0x{:08X} {}", Field<uint32_t>(garment, kGarmentConfigOffset), state);
}

void Collect(Actor& a) {
  if (a.flags & actors::kBusy) {
    return;
  }
  if (const void* garment = game::FindComponent(g_base, &a, kGarmentTypeRva)) {
    const auto wardrobe = Field<uintptr_t>(garment, kGarmentWardrobeOffset);
    if (const auto owner = memory::SafeRead<uint32_t>(wardrobe + kWardrobeOwnerOffset); wardrobe && owner) {
      g_found.clothes[*owner] += DescribeGarment(garment, a);
    } else {
      ++g_found.loose;
    }
  } else if (game::FindComponent(g_base, &a, actors::kAllyBotTypeRva)) {
    g_found.allies.push_back(actors::RefOf(&a));
  }
}

void Report() {
  std::unordered_map<uint32_t, std::string> seen;
  for (const uint32_t ref : g_found.allies) {
    const Actor* ally = actors::FindByRef(g_base, ref);
    if (!ally || !ally->model) {
      continue;
    }
    const auto clothes = g_found.clothes.find(ref);
    std::string text = clothes != g_found.clothes.end() ? clothes->second : " ninguna";
    if (const auto last = g_lastSeen.find(ref); last == g_lastSeen.end() || last->second != text) {
      const float* place = actors::PositionOf(ally);
      log::Info("[Ropa] {} (red 0x{:X}) en ({:.0f}, {:.0f}, {:.0f}):{}", actors::NameOf(ally), ally->netId, place[0], place[1],
                place[2], text);
    }
    seen[ref] = std::move(text);
  }
  if (g_found.loose != g_lastLoose) {
    g_lastLoose = g_found.loose;
    log::Info("[Ropa] Prendas que nadie lleva: {}", g_found.loose);
  }
  g_lastSeen = std::move(seen);
}

void OnFrame() {
  if (!game::session::InGame(g_base) || !game::session::IsChaosSquad(g_base)) {
    g_scan.Restart();
    g_found = {};
    g_lastSeen.clear();
    return;
  }
  const auto now = Clock::now();
  if (now >= g_next && g_scan.Step(g_base, Collect)) {
    g_next = now + kInterval;
    Report();
    g_found = {};
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

}  // namespace so::wardrobe_watch
