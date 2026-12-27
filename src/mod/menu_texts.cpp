#include "mod/menu_texts.hpp"

#include "core/hook_installer.hpp"
#include "mod/chaos_session.hpp"

#include <array>
#include <string_view>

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

struct Replacement {
  std::string_view key;
  const char* spanish;
  const char* english;  // Para cualquier otro idioma.
  bool onlyWhilePlaying = true;
};
constexpr std::array kReplacements{
    // Textos nuestros, del menú principal.
    Replacement{kOpenWorldKey, "MUNDO ABIERTO", "OPEN WORLD", false},
    Replacement{kNightDefenseKey, "DEFENSA NOCTURNA", "NIGHT DEFENSE", false},
    // Textos del juego que cambian durante una partida de Chaos Squad.
    Replacement{"TITLE_EXIT_TO_MAIN_MENU", "SALIR DE LA PARTIDA", "LEAVE MATCH"},
    Replacement{"ALERT_EXIT_TO_MAIN_MENU_TITLE", "SALIR DE LA PARTIDA", "LEAVE MATCH"},
    Replacement{"ALERT_EXIT_TO_MAIN_MENU_DESCRIPTION", "¿Quieres terminar esta partida y volver al menú principal?",
                "End this match and return to the main menu?"},
};
// Con este texto del juego sabemos si está en español.
constexpr const char* kLanguageProbeKey = "TITLE_EXIT_TO_MAIN_MENU";
constexpr std::string_view kSpanishProbe = "SALIR";

uintptr_t g_exeBase = 0;
bool g_hooked = false;
LocalizeFn g_originalLocalize = nullptr;

bool GameIsInSpanish(void* table) {
  const char* text = g_originalLocalize(table, kLanguageProbeKey);
  return text && std::string_view(text).starts_with(kSpanishProbe);
}

const char* LocalizeDetour(void* table, const char* key) {
  if (key) {
    for (const Replacement& replacement : kReplacements) {
      if (replacement.key == key && (!replacement.onlyWhilePlaying || chaos_session::Active())) {
        return GameIsInSpanish(table) ? replacement.spanish : replacement.english;
      }
    }
  }
  return g_originalLocalize(table, key);
}

}  // namespace

void Init(uintptr_t exeBase) { g_exeBase = exeBase; }

void Tick() {
  if (!g_hooked) {
    g_hooked = hook::Install("Menú", "textos traducidos", g_exeBase + kLocalizeRva, kLocalizeExpected, &LocalizeDetour,
                             &g_originalLocalize);
  }
}

}  // namespace so::menu_texts
