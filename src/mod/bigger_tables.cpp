#include "mod/bigger_tables.hpp"

#include "core/call_hook.hpp"
#include "core/log.hpp"

#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <thread>

namespace so::bigger_tables {
namespace {

using namespace std::chrono_literals;

// La llamada que arranca el motor con la configuración ya completa: (aplicación, base, configuración).
constexpr uintptr_t kStartEngineCallRva = 0x55560F;
constexpr uintptr_t kStartEngineRva = 0x17E3080;
using StartEngineFn = bool (*)(void* app, void* foundation, uint8_t* config);

// Las tres primeras son cosas que se dibujan, y el juego numera lo que dibuja con
// 18 bits: entre todas no pueden pasar de 262143. Suman 215040, así que esas crecen lo que cabe.
struct Setting {
  size_t offset;
  uint32_t expected;  // Lo que pone el juego. Si no coincide, no tocamos nada.
  uint32_t bigger;
};
constexpr std::array<Setting, 22> kSettings{{
    {0x130, 0x25000, 0x2D000},  // Modelos de la escena
    {0x13C, 0x8000, 0xA000},    // Volúmenes
    {0x148, 0x4000, 0x5000},    // Curvas
    {0x154, 0x15400, 0x2A800},  // Componentes
    {0x158, 0x20000, 0x40000},  // Entradas de componentes
    {0x15C, 0xC000, 0x18000},   // Actores
    {0x160, 0x1400, 0x2800},    // Grupos de actores
    {0x164, 0x1400, 0x2800},    // Variables de guiones
    {0x1E8, 0x5000, 0xA000},    // Eventos
    {0x1EC, 0x1400, 0x2800},    // Eventos de guiones
    {0x6C, 0x1000, 0x2000},     // Física
    {0x74, 0x800, 0x1000},      // Recursos cargados, por tipo (de aquí al final)
    {0x7C, 0x280, 0x500},
    {0x80, 0xC00, 0x1800},
    {0x8C, 0x1000, 0x2000},
    {0x90, 0x280, 0x500},
    {0x94, 0x1800, 0x3000},
    {0x98, 0x400, 0x800},
    {0x9C, 0x4000, 0x6000},
    {0xA4, 0x500, 0xA00},
    {0xA8, 0x100, 0x200},
    {0xC0, 0xB00, 0x1600},
}};
constexpr uint32_t kDrawnBefore = 215040;
constexpr uint32_t kMaxDrawn = 0x3FFFF;
static_assert(kDrawnBefore + (kSettings[0].bigger - kSettings[0].expected) + (kSettings[1].bigger - kSettings[1].expected) +
                  (kSettings[2].bigger - kSettings[2].expected) <= kMaxDrawn);

// El código tarda en descifrarse, pero el motor arranca poco después: hay que mirar muy seguido.
constexpr auto kPollInterval = 1ms;
constexpr auto kGiveUpAfter = 60s;

// Dónde lleva la cuenta cada tabla una vez en marcha. Las de eventos no están: dan vueltas
// (al llegar al final siguen por el principio), y su cuenta no dice qué tan llenas van.
struct Table {
  const char* name;
  uintptr_t capacity;
  uintptr_t used;
};
constexpr uintptr_t kManager = 0x4278740;
constexpr std::array<Table, 7> kTables{{
    {"modelos", kManager + 0x20, kManager + 0x24},
    {"volúmenes", kManager + 0xA0, kManager + 0xA4},
    {"curvas", kManager + 0x2F8, kManager + 0x2FC},
    {"efectos", kManager + 0x288, kManager + 0x28C},
    {"componentes", kManager + 0x854, kManager + 0x850},
    {"actores", kManager + 0x8AC, kManager + 0x8A8},
    {"física", 0x42B5AB0, 0x42B5AB4},
}};

// Los recursos cargados van por tipo; cada tipo tiene su propio gestor.
constexpr size_t kAssetCapacityOffset = 0x60;
constexpr size_t kAssetUsedOffset = 0x64;
constexpr std::array<uintptr_t, 11> kAssetManagers{0x376D520, 0x3768820, 0x37A6E00, 0x37A6760, 0x3793A00, 0x376A7D0,
                                                   0x3792910, 0x3792A20, 0x427D0F0, 0x3770280, 0x377AA90};

uintptr_t g_base = 0;
std::atomic<bool> g_enlarged{false};

uint32_t& Field(uint8_t* config, size_t offset) { return *reinterpret_cast<uint32_t*>(config + offset); }

bool IsExpected(uint8_t* config) {
  for (const Setting& setting : kSettings) {
    if (Field(config, setting.offset) != setting.expected) {
      log::Warn("[Tablas] El tamaño en +0x{:X} es {} y esperaba {}; no cambio ninguno", setting.offset,
                Field(config, setting.offset), setting.expected);
      return false;
    }
  }
  return true;
}

bool StartEngineDetour(void* app, void* foundation, uint8_t* config) {
  if (IsExpected(config)) {
    for (const Setting& setting : kSettings) {
      Field(config, setting.offset) = setting.bigger;
    }
    g_enlarged = true;
    log::Info("[Tablas] El juego arranca con tablas más grandes");
  }
  const bool started = reinterpret_cast<StartEngineFn>(g_base + kStartEngineRva)(app, foundation, config);
  if (!started) {
    log::Error("[Tablas] El motor del juego no pudo arrancar{}", g_enlarged ? " con las tablas grandes" : "");
  }
  return started;
}

void WaitAndHook() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  const auto deadline = std::chrono::steady_clock::now() + kGiveUpAfter;
  auto result = hook::CallHookResult::NotReady;
  while (result == hook::CallHookResult::NotReady && std::chrono::steady_clock::now() < deadline) {
    result = hook::RedirectCall(g_base + kStartEngineCallRva, g_base + kStartEngineRva,
                                reinterpret_cast<const void*>(&StartEngineDetour));
    if (result == hook::CallHookResult::NotReady) {
      std::this_thread::sleep_for(kPollInterval);
    }
  }
  if (result == hook::CallHookResult::Installed) {
    log::Info("[Tablas] Listo para agrandar las tablas cuando arranque el motor");
  } else {
    log::Warn("[Tablas] No pude preparar el cambio; el juego sigue con sus tablas normales");
  }
}

void Keep(Fullest& fullest, const char* name, uint32_t used, uint32_t capacity) {
  const int percent = capacity == 0 ? 0 : static_cast<int>(used * uint64_t{100} / capacity);
  if (percent > fullest.percent) {
    fullest = {name, used, capacity, percent};
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  std::thread(&WaitAndHook).detach();
}

bool Enlarged() { return g_enlarged; }

Fullest FindFullest(uintptr_t exeBase) {
  const auto read = [exeBase](uintptr_t rva) { return *reinterpret_cast<const uint32_t*>(exeBase + rva); };
  Fullest fullest{"ninguna", 0, 0, 0};
  for (const Table& table : kTables) {
    Keep(fullest, table.name, read(table.used), read(table.capacity));
  }
  for (const uintptr_t manager : kAssetManagers) {
    Keep(fullest, "recursos", read(manager + kAssetUsedOffset), read(manager + kAssetCapacityOffset));
  }
  return fullest;
}

}  // namespace so::bigger_tables
