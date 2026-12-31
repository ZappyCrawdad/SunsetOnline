#include "mod/player_freedom.hpp"

#include "core/hook_installer.hpp"
#include "core/log.hpp"
#include "game/game_info.hpp"
#include "game/players.hpp"
#include "game/session.hpp"
#include "mod/frame_events.hpp"
#include "mod/own_pace.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace so::player_freedom {
namespace {

// --- El personaje -----------------------------------------------------------------
// CinematicPlayerState on / off (personaje, opciones): oculta la interfaz, bloquea los controles...
constexpr uintptr_t kPlayerStateOnRva = 0x453430;
constexpr std::array<uint8_t, 15> kPlayerStateOnExpected{
    0x40, 0x57,                                            // push rdi
    0x48, 0x83, 0xEC, 0x50,                                // sub rsp, 0x50
    0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE, 0xFF, 0xFF, 0xFF,  // mov qword ptr [rsp+0x20], -2
};
constexpr uintptr_t kPlayerStateOffRva = 0x453690;
constexpr std::array<uint8_t, 15> kPlayerStateOffExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x48, 0x89, 0x74, 0x24, 0x10,  // mov [rsp+0x10], rsi
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
constexpr uint32_t kOptionControls = 0x1;  // Bloquear los controles del personaje.
using PlayerStateFn = void (*)(void* hero, const uint32_t* options);

// HeroLock(personaje, orden): bloquea o suelta los controles. La orden es un número fijo.
constexpr uintptr_t kHeroLockRva = 0x452C40;
constexpr std::array<uint32_t, 3> kLockOrders{0x02FD8897, 0xBE6CA2F6, 0xC07F559B};
constexpr std::array<uint32_t, 2> kUnlockOrders{0xF6FD8E51, 0x14B6EA69};
using HeroLockFn = void (*)(void* hero, const uint32_t* order);

// --- La interfaz --------------------------------------------------------------------
// HandleHide(acción, partes): un guion oculta la interfaz, o algunas de sus partes.
constexpr uintptr_t kHideHudRva = 0x274DB0;
constexpr uint32_t kWholeHud = 0x1;
using HideHudFn = void (*)(void* action, const uint32_t* parts);

// ApplyHudState(estado): el anfitrión comparte qué partes van ocultas y cada PC lo cumple aquí.
constexpr uintptr_t kApplyHudStateRva = 0x4D8CB0;
constexpr size_t kHiddenPartsOffset = 0x48;
using ApplyHudStateFn = bool (*)(void* state);

constexpr uintptr_t kGetHudRva = 0x52B7D0;   // (jugador de esta PC) -> HUD
constexpr uintptr_t kShowHudRva = 0x52FCB0;  // (HUD, motivo, de golpe, animada)
constexpr size_t kHudVisibleOffset = 0xD6;
constexpr int kReasonScript = 2;

constexpr std::array<uint8_t, 10> kSmallFunctionExpected{
    0x48, 0x89, 0x5C, 0x24, 0x08,  // mov [rsp+0x08], rbx
    0x57,                          // push rdi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};
constexpr std::array<uint8_t, 10> kApplyHudStateExpected{
    0x48, 0x89, 0x5C, 0x24, 0x18,  // mov [rsp+0x18], rbx
    0x56,                          // push rsi
    0x48, 0x83, 0xEC, 0x20,        // sub rsp, 0x20
};

uintptr_t g_base = 0;
bool g_onHooked = false;
bool g_offHooked = false;
bool g_lockHooked = false;
bool g_hideHooked = false;
bool g_applyHooked = false;
PlayerStateFn g_on = nullptr;
PlayerStateFn g_off = nullptr;
HeroLockFn g_lock = nullptr;
HideHudFn g_hideHud = nullptr;
ApplyHudStateFn g_applyHudState = nullptr;

// Solo en el hilo del juego.
std::vector<void*> g_skipped;  // Personajes a los que no les pusimos el estado: tampoco hay que quitárselo.
std::vector<void*> g_standIns;  // Personajes en cuyo lugar se lo pusimos al de esta PC.
uint32_t g_held = 0;           // Lo que un guion le quitó al personaje de esta PC y no le ha devuelto.
bool g_hudHidden = false;      // Un guion ocultó toda la interfaz.

template <class T>
T& Field(void* object, size_t offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool IsOneOf(std::span<const uint32_t> orders, uint32_t order) { return std::ranges::find(orders, order) != orders.end(); }

void* MyHero() { return game::players::ActorOf(g_base, game::players::LocalHandle(g_base)); }

// Los guiones siempre nombran al personaje del anfitrión. Si la misión es de este invitado, y
// el anfitrión está lejos, a quien hay que ocultar y bloquear durante la escena es al suyo.
bool MeantForMe(void* hero) {
  return own_pace::Far() && !own_pace::Apart() && game::session::IsGuest(g_base) && hero != MyHero();
}

void PlayerStateOnDetour(void* hero, const uint32_t* options) {
  if (own_pace::Apart()) {
    log::Info("[Libre] Un guion bloquea a un personaje (0x{:X}); la misión es de otro que está lejos, no lo cumplo", *options);
    g_skipped.push_back(hero);
    return;
  }
  std::erase(g_skipped, hero);  // Si quedó uno viejo sin terminar, ya no cuenta.
  if (void* mine = MeantForMe(hero) ? MyHero() : nullptr) {
    log::Info("[Libre] Un guion prepara al personaje del anfitrión para una escena mía (0x{:X}); se lo aplico al mío", *options);
    g_standIns.push_back(hero);
    hero = mine;
  }
  if (hero && hero == MyHero()) {
    g_held |= *options;
  }
  g_on(hero, options);
}

void PlayerStateOffDetour(void* hero, const uint32_t* options) {
  if (const auto skipped = std::ranges::find(g_skipped, hero); skipped != g_skipped.end()) {
    g_skipped.erase(skipped);
    return;
  }
  if (const auto standIn = std::ranges::find(g_standIns, hero); standIn != g_standIns.end()) {
    g_standIns.erase(standIn);
    hero = MyHero();
  }
  if (hero && hero == MyHero()) {
    g_held &= ~*options;
  }
  g_off(hero, options);
}

void HeroLockDetour(void* hero, const uint32_t* order) {
  const bool locks = IsOneOf(kLockOrders, *order);
  if (locks && own_pace::Apart()) {
    log::Info("[Libre] Un guion quita los controles; la misión es de otro que está lejos, no lo cumplo");
    return;
  }
  if (hero && hero == MyHero()) {
    if (locks) {
      g_held |= kOptionControls;
    } else if (IsOneOf(kUnlockOrders, *order)) {
      g_held &= ~kOptionControls;
    }
  }
  g_lock(hero, order);
}

void HideHudDetour(void* action, const uint32_t* parts) {
  if (own_pace::Apart()) {
    log::Info("[Libre] Un guion oculta la interfaz (0x{:X}); la misión es de otro que está lejos, no lo cumplo", *parts);
    return;
  }
  g_hudHidden = g_hudHidden || (*parts & kWholeHud);
  g_hideHud(action, parts);
}

bool ApplyHudStateDetour(void* state) {
  auto& hidden = Field<uint32_t>(state, kHiddenPartsOffset);
  if (hidden == 0 || !own_pace::Apart()) {
    g_hudHidden = g_hudHidden || (hidden & kWholeHud);
    return g_applyHudState(state);
  }
  // Para esta PC, como si no hubiera nada oculto. El valor compartido no se toca.
  log::Info("[Libre] El anfitrión comparte que la interfaz va oculta (0x{:X}); aquí se queda", hidden);
  const uint32_t shared = std::exchange(hidden, 0U);
  const bool done = g_applyHudState(state);
  hidden = shared;
  return done;
}

// Deshace lo que se cumplió antes de saber que la misión era de otro.
void GiveBack() {
  if (void* hero = g_held != 0 ? MyHero() : nullptr; hero && g_off) {
    log::Info("[Libre] La misión es de otro que está lejos: devuelvo los controles (0x{:X})", g_held);
    const uint32_t held = std::exchange(g_held, 0U);
    g_off(hero, &held);
  }
  if (std::exchange(g_hudHidden, false)) {
    void* hud = reinterpret_cast<void* (*)(int)>(g_base + kGetHudRva)(0);
    if (hud && !Field<bool>(hud, kHudVisibleOffset)) {
      log::Info("[Libre] La misión es de otro que está lejos: devuelvo la interfaz");
      reinterpret_cast<void (*)(void*, int, bool, bool)>(g_base + kShowHudRva)(hud, kReasonScript, false, false);
    }
  }
}

void OnFrame() {
  if (g_held == 0 && !g_hudHidden && g_skipped.empty() && g_standIns.empty()) {
    return;
  }
  if (!game::IsCurrentMode({g_base}, game::GameMode::Gameplay)) {
    g_standIns.clear();
    g_skipped.clear();  // El personaje y la interfaz se rehacen con la partida.
    g_held = 0;
    g_hudHidden = false;
  } else if (own_pace::Apart()) {
    GiveBack();
  }
}

}  // namespace

void Init(uintptr_t exeBase) {
  g_base = exeBase;
  frame_events::Subscribe(&OnFrame);
}

void Tick() {
  // Primero el que devuelve: sin él, un estado que no pusimos se quitaría de todos modos.
  if (!g_offHooked) {
    g_offHooked = hook::Install("Libre", "devolver los controles al terminar una escena", g_base + kPlayerStateOffRva,
                                kPlayerStateOffExpected, &PlayerStateOffDetour, &g_off);
  }
  if (g_off && !g_onHooked) {
    g_onHooked = hook::Install("Libre", "quitar los controles durante una escena", g_base + kPlayerStateOnRva,
                               kPlayerStateOnExpected, &PlayerStateOnDetour, &g_on);
  }
  if (!g_lockHooked) {
    g_lockHooked = hook::Install("Libre", "bloquear los controles desde un guion", g_base + kHeroLockRva,
                                 kSmallFunctionExpected, &HeroLockDetour, &g_lock);
  }
  if (!g_hideHooked) {
    g_hideHooked = hook::Install("Libre", "ocultar la interfaz desde un guion", g_base + kHideHudRva,
                                 kSmallFunctionExpected, &HideHudDetour, &g_hideHud);
  }
  if (!g_applyHooked) {
    g_applyHooked = hook::Install("Libre", "interfaz oculta que comparte el anfitrión", g_base + kApplyHudStateRva,
                                  kApplyHudStateExpected, &ApplyHudStateDetour, &g_applyHudState);
  }
}

}  // namespace so::player_freedom
