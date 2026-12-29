#include "mod/hero_look.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "core/memory.hpp"
#include "game/component.hpp"
#include "game/game_info.hpp"
#include "mod/chaos_session.hpp"
#include "mod/frame_events.hpp"
#include "mod/player_guard.hpp"

#include <array>
#include <atomic>
#include <format>
#include <string>
#include <vector>

#include <windows.h>

namespace so::hero_look {
namespace {

// SunsetVanityEquippedInventory: la lista de lo que el personaje lleva puesto.
constexpr uintptr_t kUpdateRva = 0x333CA0;
constexpr std::array<uint8_t, 9> kUpdateExpected{0x40, 0x53, 0x48, 0x83, 0xEC, 0x70, 0x48, 0x8B, 0x01};
// Primer aspecto de un personaje de esta PC: el inicial, si la partida no trae otro.
constexpr uintptr_t kFirstLookOwnRva = 0x3322A0;
constexpr std::array<uint8_t, 9> kFirstLookOwnExpected{0x41, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01};
// Primer aspecto de un personaje de otra PC: ropa interior hasta que llegue el suyo.
constexpr uintptr_t kFirstLookRemoteRva = 0x332190;
constexpr std::array<uint8_t, 9> kFirstLookRemoteExpected{0x40, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01};
// AplicarEquipo(sistema, actor, nombre del equipo, modo).
constexpr uintptr_t kApplyLoadoutRva = 0x126F030;
constexpr std::array<uint8_t, 5> kApplyLoadoutExpected{0x48, 0x89, 0x5C, 0x24, 0x08};

// Funciones y campos de la lista.
constexpr size_t kIsOwnerSlot = 0x30 / 8;
constexpr size_t kRemoveIncompatibleSlot = 0x378 / 8;
constexpr uintptr_t kGetActorRva = 0x12794B0;
constexpr uintptr_t kHasItemsRva = 0x332C30;
constexpr uintptr_t kDressRva = 0x333ED0;          // Pone cada cosa equipada.
constexpr uintptr_t kDropPendingRva = 0x333410;    // Vacía lo que esperaba para ponerse.
constexpr size_t kFirstLookDoneOffset = 0x125;
constexpr size_t kUsingUnderwearOffset = 0x134;

// Recorrer la lista: Begin(lista, &it); IsValid(&it); Get(&it); Next(&it).
constexpr uintptr_t kItemsBeginRva = 0x1279440;
constexpr uintptr_t kItemsGetRva = 0x1272660;
constexpr uintptr_t kItemsIsValidRva = 0x1272670;
constexpr uintptr_t kItemsNextRva = 0x1272680;
constexpr size_t kItemDefinitionSlot = 0xE0 / 8;
constexpr size_t kDefinitionIdOffset = 0x10;
struct ItemIterator {
  alignas(8) std::array<uint8_t, 0x60> bytes{};
};

// SkinManager: las piezas que se ven en pantalla.
constexpr uintptr_t kSkinManagerTypeRva = 0x41D4EF0;
constexpr uintptr_t kClearSkinsRva = 0x11C3560;
constexpr uintptr_t kIsLoadingSkinsRva = 0x11C2CD0;
constexpr uintptr_t kHasSkinRva = 0x11C2790;
constexpr int kAllSkins = 0x1B;
constexpr size_t kBodyIdOffset = 0x58;
constexpr size_t kBodyTypeOffset = 0x5C;
constexpr size_t kSkinCountOffset = 0xEC;
constexpr size_t kSkinsOffset = 0xF0;
constexpr size_t kSkinSize = 0x350;
constexpr size_t kSkinIdOffset = 0x24;
constexpr uint32_t kMaxSkins = 128;  // Lo que caben en sus marcas de "ocupado".

constexpr uint64_t kSettleMs = 1000;  // Sin novedades este tiempo: ya se puede volver a vestir.
constexpr uint64_t kReportMs = 250;
constexpr int kMaxReports = 25;       // Por personaje, para no llenar el log.

// Lo que lleva puesto y lo que se ve. Si dos fotos son iguales, nada cambió.
struct Look {
  uint32_t bodyId = 0;
  int32_t bodyType = 0;
  std::vector<uint32_t> items;
  std::vector<uint32_t> skins;
  bool operator==(const Look&) const = default;
};

uintptr_t g_exeBase = 0;
bool g_updateHooked = false;
bool g_ownHooked = false;
bool g_remoteHooked = false;
bool g_loadoutHooked = false;

void (*g_originalUpdate)(void*, float) = nullptr;
void (*g_originalFirstLookOwn)(void*) = nullptr;
void (*g_originalFirstLookRemote)(void*) = nullptr;
void (*g_originalApplyLoadout)(void*, void*, const char*, int) = nullptr;

// Solo se comparan, nunca se leen: pueden ser de un personaje ya borrado.
std::atomic<void*> g_localActor{nullptr};
std::atomic<uint64_t> g_lastEventMs{0};  // Último cambio de aspecto pedido por el juego.
std::atomic<bool> g_needsDressing{false};

void* g_reportedInventory = nullptr;
Look g_reportedLook;
int g_reports = 0;
uint64_t g_lastReportMs = 0;

template <class Fn>
Fn GameFunction(uintptr_t rva) {
  return reinterpret_cast<Fn>(g_exeBase + rva);
}

template <class Fn>
Fn VirtualFunction(void* object, size_t slot) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[slot]);
}

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool IsOwner(void* inventory) { return VirtualFunction<bool (*)(void*)>(inventory, kIsOwnerSlot)(inventory); }
void* ActorOf(void* inventory) { return GameFunction<void* (*)(void*)>(kGetActorRva)(inventory); }

std::vector<uint32_t> ItemsOf(void* inventory) {
  std::vector<uint32_t> ids;
  ItemIterator it;
  GameFunction<void* (*)(void*, ItemIterator*)>(kItemsBeginRva)(inventory, &it);
  while (GameFunction<bool (*)(ItemIterator*)>(kItemsIsValidRva)(&it)) {
    if (void* item = GameFunction<void* (*)(ItemIterator*)>(kItemsGetRva)(&it)) {
      if (void* definition = VirtualFunction<void* (*)(void*)>(item, kItemDefinitionSlot)(item)) {
        ids.push_back(Field<uint32_t>(definition, kDefinitionIdOffset));
      }
    }
    GameFunction<void (*)(ItemIterator*)>(kItemsNextRva)(&it);
  }
  return ids;
}

std::vector<uint32_t> SkinsOf(void* skinManager) {
  std::vector<uint32_t> ids;
  auto* skins = Field<uint8_t*>(skinManager, kSkinsOffset);
  const uint32_t count = Field<uint32_t>(skinManager, kSkinCountOffset);
  if (!skins || count > kMaxSkins) {
    return ids;
  }
  for (uint32_t i = 0; i < count; ++i) {
    if (GameFunction<bool (*)(void*, uint32_t)>(kHasSkinRva)(skinManager, i)) {
      ids.push_back(Field<uint32_t>(skins + i * kSkinSize, kSkinIdOffset));
    }
  }
  return ids;
}

Look LookOf(void* inventory, void* skinManager) {
  return {Field<uint32_t>(skinManager, kBodyIdOffset), Field<int32_t>(skinManager, kBodyTypeOffset), ItemsOf(inventory),
          SkinsOf(skinManager)};
}

std::string Join(const std::vector<uint32_t>& ids) {
  std::string text;
  for (const uint32_t id : ids) {
    text += std::format("{}{:08X}", text.empty() ? "" : " ", id);
  }
  return text.empty() ? "nada" : text;
}

// Apunta el aspecto del jugador de esta PC cuando cambia.
void ReportChanges(void* inventory, void* skinManager, uint64_t now) {
  if (inventory != g_reportedInventory) {
    g_reportedInventory = inventory;
    g_reportedLook = {};
    g_reports = 0;
    g_lastReportMs = 0;
  }
  if (g_reports >= kMaxReports || now - g_lastReportMs < kReportMs) {
    return;
  }
  g_lastReportMs = now;
  Look look = LookOf(inventory, skinManager);
  if (look == g_reportedLook) {
    return;
  }
  log::Info("[Aspecto] {} | propio = {} | provisional = {} | cuerpo {:08X} tipo {} | equipado: {} | se ve: {}",
            chaos_session::Active() ? "Chaos Squad" : "Campaña", IsOwner(inventory),
            Field<bool>(inventory, kUsingUnderwearOffset), look.bodyId, look.bodyType, Join(look.items), Join(look.skins));
  g_reportedLook = std::move(look);
  ++g_reports;
}

// Quita todo y lo viste otra vez con lo equipado, en el mismo orden que el juego (+0x333D97).
void DressAgain(void* inventory, void* skinManager) {
  GameFunction<void (*)(void*, int, bool, bool)>(kClearSkinsRva)(skinManager, kAllSkins, false, false);
  Field<bool>(inventory, kUsingUnderwearOffset) = false;
  VirtualFunction<void (*)(void*, void*)>(inventory, kRemoveIncompatibleSlot)(inventory, nullptr);
  GameFunction<bool (*)(void*)>(kDressRva)(inventory);
  GameFunction<void (*)(void*)>(kDropPendingRva)(inventory);
}

bool ReadyToDress(void* inventory, void* skinManager, uint64_t now) {
  return now - g_lastEventMs >= kSettleMs && Field<bool>(inventory, kFirstLookDoneOffset) &&
         GameFunction<bool (*)(void*)>(kHasItemsRva)(inventory) &&
         !GameFunction<bool (*)(void*)>(kIsLoadingSkinsRva)(skinManager);
}

void UpdateDetour(void* inventory, float dt) {
  g_originalUpdate(inventory, dt);
  void* actor = ActorOf(inventory);
  if (!actor || actor != g_localActor) {
    return;
  }
  void* skinManager = game::FindComponent(g_exeBase, actor, kSkinManagerTypeRva);
  if (!skinManager) {
    return;
  }
  const uint64_t now = GetTickCount64();
  ReportChanges(inventory, skinManager, now);
  if (g_needsDressing && chaos_session::Active() && ReadyToDress(inventory, skinManager, now)) {
    g_needsDressing = false;
    log::Info("[Aspecto] Personaje listo: lo visto de nuevo solo con lo que lleva equipado");
    DressAgain(inventory, skinManager);
  }
}

// El juego acaba de cambiar el aspecto por su cuenta: habrá que revisarlo.
// Mientras carga aún no sabemos cuál es el nuestro, así que ahí vale cualquiera.
void OnGameChangedLook(void* actor) {
  void* local = g_localActor;
  if (local && actor != local) {
    return;
  }
  g_lastEventMs = GetTickCount64();
  g_needsDressing = true;
}

void FirstLookOwnDetour(void* inventory) {
  log::Info("[Aspecto] Personaje {}: primer aspecto como propio (propio = {}, equipado: {})", ActorOf(inventory),
            IsOwner(inventory), Join(ItemsOf(inventory)));
  g_originalFirstLookOwn(inventory);
  OnGameChangedLook(ActorOf(inventory));
}

void FirstLookRemoteDetour(void* inventory) {
  log::Info("[Aspecto] Personaje {}: primer aspecto como ajeno (propio = {}, equipado: {})", ActorOf(inventory),
            IsOwner(inventory), Join(ItemsOf(inventory)));
  g_originalFirstLookRemote(inventory);
  OnGameChangedLook(ActorOf(inventory));
}

void ApplyLoadoutDetour(void* system, void* actor, const char* name, int mode) {
  std::array<char, 160> text{};
  memory::SafeCopy(reinterpret_cast<uintptr_t>(name), text.data(), text.size() - 1);
  log::Info("[Aspecto] Personaje {}: equipo \"{}\" (modo {})", actor, text.data(), mode);
  g_originalApplyLoadout(system, actor, name, mode);
  OnGameChangedLook(actor);
}

void OnFrame() {
  static const auto exe = memory::MainModule();
  const bool playing = exe && game::IsCurrentMode(*exe, game::GameMode::Gameplay);
  g_localActor = playing ? player_guard::LocalActor() : nullptr;
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_exeBase = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  if (!g_updateHooked) {
    g_updateHooked = hook::Install("Aspecto", "actualizar ropa", g_exeBase + kUpdateRva, kUpdateExpected, &UpdateDetour, &g_originalUpdate);
  }
  if (!g_ownHooked) {
    g_ownHooked = hook::Install("Aspecto", "primer aspecto propio", g_exeBase + kFirstLookOwnRva, kFirstLookOwnExpected, &FirstLookOwnDetour, &g_originalFirstLookOwn);
  }
  if (!g_remoteHooked) {
    g_remoteHooked = hook::Install("Aspecto", "primer aspecto ajeno", g_exeBase + kFirstLookRemoteRva, kFirstLookRemoteExpected, &FirstLookRemoteDetour, &g_originalFirstLookRemote);
  }
  if (!g_loadoutHooked) {
    g_loadoutHooked = hook::Install("Aspecto", "aplicar equipo", g_exeBase + kApplyLoadoutRva, kApplyLoadoutExpected, &ApplyLoadoutDetour, &g_originalApplyLoadout);
  }
}

}  // namespace so::hero_look
