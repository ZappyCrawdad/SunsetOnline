#include "mod/menu_texts.hpp"

#include "core/hook_installer.hpp"
#include "game/session.hpp"
#include "mod/chaos_session.hpp"

#include <array>
#include <string_view>
#include <utility>
#include <vector>

namespace so::menu_texts {
namespace {

// Localize(tabla, clave) -> texto en el idioma del juego (UTF-8).
constexpr uintptr_t kLocalizeRva = 0x192A690;
constexpr std::array<uint8_t, 15> kLocalizeExpected{
    0x40, 0x53,              // push rbx
    0x48, 0x83, 0xEC, 0x20,  // sub rsp, 0x20
    0x48, 0x8B, 0xC2,        // mov rax, rdx
    0x48, 0x8B, 0xD9,        // mov rbx, rcx
    0x48, 0x8B, 0xC8,        // mov rcx, rax
};
using LocalizeFn = const char* (*)(void* table, const char* key);

enum class When { InCampaign, InChaosSquad };

struct Replacement {
  When when;
  std::string_view key;
  const char* spanish;
  const char* english;  // Para cualquier otro idioma.
};
constexpr std::array kReplacements{
    Replacement{When::InChaosSquad, "TITLE_EXIT_TO_MAIN_MENU", "SALIR DE PELOTÓN CAOS", "LEAVE CHAOS SQUAD"},
    Replacement{When::InChaosSquad, "ALERT_EXIT_TO_MAIN_MENU_TITLE", "SALIR DE PELOTÓN CAOS", "LEAVE CHAOS SQUAD"},
    Replacement{When::InChaosSquad, "ALERT_EXIT_TO_MAIN_MENU_DESCRIPTION", "¿Quieres salir de esta partida de Pelotón Caos y volver a la campaña?",
                "Leave this Chaos Squad match and return to the campaign?"},
    // El aviso de la pestaña "Pelotón Caos": el juego solo traía el de volver a la campaña.
    Replacement{When::InCampaign, "CS_RESULTS_RETURNTOCAMPAIGN", "JUGAR PELOTÓN CAOS", "PLAY CHAOS SQUAD"},
    Replacement{When::InCampaign, "CS_RETURNTOCAMPAIGN_TEXT",
                "¿Quieres salir de la campaña y empezar una partida de Pelotón Caos?",
                "Leave the campaign and start a Chaos Squad match?"},
};
// Con este texto del juego sabemos si está en español.
constexpr const char* kLanguageProbeKey = "TITLE_EXIT_TO_MAIN_MENU";
constexpr std::string_view kSpanishProbe = "SALIR";

uintptr_t g_exeBase = 0;
bool g_hooked = false;
LocalizeFn g_originalLocalize = nullptr;

struct OwnText {
  std::string key;
  TextFn make;
  std::string last;  // El juego recibe un puntero: el texto tiene que seguir existiendo.
};
std::vector<OwnText> g_ownTexts;

bool GameIsInSpanish(void* table) {
  const char* text = g_originalLocalize(table, kLanguageProbeKey);
  return text && std::string_view(text).starts_with(kSpanishProbe);
}

const char* LocalizeDetour(void* table, const char* key) {
  if (key) {
    const When now = chaos_session::Active() || game::session::IsChaosSquad(g_exeBase) ? When::InChaosSquad : When::InCampaign;
    for (OwnText& own : g_ownTexts) {
      if (own.key == key) {
        own.last = own.make(GameIsInSpanish(table));
        return own.last.c_str();
      }
    }
    for (const Replacement& replacement : kReplacements) {
      if (replacement.when == now && replacement.key == key) {
        return GameIsInSpanish(table) ? replacement.spanish : replacement.english;
      }
    }
  }
  return g_originalLocalize(table, key);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Register(std::string key, TextFn text) { g_ownTexts.push_back({std::move(key), text, {}}); }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Menú", "textos traducidos", g_exeBase + kLocalizeRva, kLocalizeExpected, &LocalizeDetour,
                             &g_originalLocalize);
  }
}

}  // namespace so::menu_texts
