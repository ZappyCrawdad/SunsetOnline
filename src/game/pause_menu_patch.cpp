#include "game/pause_menu_patch.hpp"

#include <array>
#include <span>
#include <string_view>

namespace so::game::pause_menu_patch {
namespace {

using flash::Bytes;

// Principio de PauseMenuManager(), la función que arma la lista de pestañas.
constexpr std::array<uint8_t, 43> kShellStart{
    0xF1, 0xAA, 0x23, 0xF0, 0x78, 0xD0, 0x30, 0xF0, 0x79, 0xD0, 0x49, 0x00, 0xEF, 0x01, 0xB9, 0x1F, 0x00, 0xC9,
    0x01, 0xF0, 0x7D, 0xD0, 0x5D, 0x48, 0x4A, 0x48, 0x00, 0x68, 0xB6, 0x07, 0xF0, 0x7E, 0xD0, 0x5D, 0x95, 0x02,
    0x4A, 0x95, 0x02, 0x00, 0x68, 0xB8, 0x07,
};
// La última pestaña: _headerInfo[5] = {label: Localize("TITLE_OPTIONS"), icon: "options", reference: "options", ...}
constexpr std::array<uint8_t, 57> kOptionsTab{
    0xF0, 0xB3, 0x01, 0xD0, 0x66, 0xAD, 0x07, 0x24, 0x05, 0x2C, 0x8F, 0x0A, 0xF0, 0xB3, 0x01, 0x5D, 0xBC, 0x03,
    0x2C, 0xB3, 0x23, 0x46, 0xBC, 0x03, 0x01, 0x2C, 0xA4, 0x0D, 0x2C, 0xD1, 0x0A, 0x2C, 0xFC, 0x15, 0x2C, 0xD1,
    0x0A, 0x2C, 0xAD, 0x23, 0xF0, 0xB6, 0x01, 0x24, 0x00, 0x2C, 0x81, 0x22, 0xF0, 0xB7, 0x01, 0x27, 0x55, 0x05,
    0x61, 0xD8, 0x0F,
};
constexpr uint8_t kChaosTabIndex = 6;

// Lo que cambia en la pestaña nueva: el texto, el icono y la pantalla que abre.
constexpr std::array<std::string_view, 3> kChaosTabTexts{"BUTTON_CHAOSSQUAD", "multiplayer", "pauseMultiplayer"};

// MultiplayerMenu.ButtonA(): "si ya estamos en Pelotón Caos, pregunta; si no, entra".
constexpr std::array<uint8_t, 28> kButtonStart{
    0xD0, 0x30, 0xD0, 0x66, 0xEE, 0x04, 0x96, 0x2A, 0x11, 0x06, 0x00, 0x00, 0x29, 0xD0, 0x66, 0xE6, 0x04, 0x96,
    0x12, 0x01, 0x00, 0x00, 0x47, 0xD0, 0x66, 0xEF, 0x04, 0x11,
};
constexpr std::array<uint8_t, 5> kIfAlreadyInChaos{0xD0, 0x66, 0xEF, 0x04, 0x11};  // if (this.chaosModeInProgress)
constexpr std::array<uint8_t, 5> kIfTrue{0x26, 0x02, 0x02, 0x02, 0x11};            // if (true)

// MultiplayerMenu.Refresh(instalado, conectado): _chaosAllowed = instalado && conectado.
constexpr std::array<uint8_t, 14> kAllowedCheck{0xD0, 0xD1, 0x76, 0x2A, 0x12, 0x03, 0x00,
                                                0x00, 0x29, 0xD2, 0x76, 0x68, 0xE6, 0x04};
constexpr std::array<uint8_t, 14> kAlwaysAllowed{0xD0, 0x26, 0x02, 0x02, 0x02, 0x02, 0x02,
                                                 0x02, 0x02, 0x02, 0x02, 0x68, 0xE6, 0x04};

// MultiplayerMenu.Intro(): empieza la animación y pide las imágenes.
constexpr std::array<uint8_t, 24> kIntroStart{0xD0, 0x30, 0xD0, 0x4E, 0xEB, 0x03, 0x00, 0x5E, 0xD9, 0x07, 0x26, 0x68,
                                              0xD9, 0x07, 0x5D, 0x8B, 0x08, 0x2C, 0xBF, 0x0C, 0x4F, 0x8B, 0x08, 0x01};
constexpr std::array<uint8_t, 7> kHeroesImage{0x2C, 0xC0, 0x0C, 0xD0, 0x66, 0xE9, 0x04};   // ("...leaderboard_art", bg_image
constexpr std::array<uint8_t, 4> kBackgroundClip{0xD0, 0x66, 0xE9, 0x04};                  // this.bg_image
constexpr std::array<uint8_t, 9> kMoveToLeft{0xD0, 0x66, 0xE9, 0x04, 0x24, 0x00, 0x61, 0xFD, 0x06};  // bg_image.x = 0

void Append(Bytes& out, std::span<const uint8_t> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

// La misma instrucción que arma la pestaña de opciones, con nuestros textos.
Bytes BuildChaosTab(uint32_t firstText) {
  constexpr std::array<uint8_t, 13> kTabAndLabel{0xD0, 0x66, 0xAD, 0x07, 0x24, kChaosTabIndex, 0x2C,
                                                 0x8F, 0x0A, 0x5D, 0xBC, 0x03, 0x2C};
  constexpr std::array<uint8_t, 8> kLocalizeAndIcon{0x46, 0xBC, 0x03, 0x01, 0x2C, 0xA4, 0x0D, 0x2C};
  constexpr std::array<uint8_t, 4> kReference{0x2C, 0xFC, 0x15, 0x2C};
  constexpr std::array<uint8_t, 14> kRest{0x2C, 0xAD, 0x23, 0x24, 0x00, 0x2C, 0x81,
                                          0x22, 0x27, 0x55, 0x05, 0x61, 0xD8, 0x0F};
  Bytes code;
  Append(code, kTabAndLabel);
  flash::AppendNumber(code, firstText);
  Append(code, kLocalizeAndIcon);
  flash::AppendNumber(code, firstText + 1);
  Append(code, kReference);
  flash::AppendNumber(code, firstText + 2);
  Append(code, kRest);
  return code;
}

}  // namespace

bool AddChaosSquadTab(Bytes& pauseShell) {
  Bytes patched = pauseShell;
  const auto firstText = flash::AddStrings(patched, kChaosTabTexts);
  if (!firstText) {
    return false;
  }
  Bytes tabs(kOptionsTab.begin(), kOptionsTab.end());
  Append(tabs, BuildChaosTab(*firstText));
  if (!flash::ReplaceInMethod(patched, kShellStart, kOptionsTab, tabs)) {
    return false;
  }
  pauseShell = std::move(patched);
  return true;
}

bool AdaptChaosSquadScreen(Bytes& chaosScreen) {
  Bytes patched = chaosScreen;
  if (!flash::ReplaceInMethod(patched, kButtonStart, kIfAlreadyInChaos, kIfTrue) ||
      !flash::ReplaceBytes(patched, kAllowedCheck, kAlwaysAllowed)) {
    return false;
  }
  chaosScreen = std::move(patched);
  return true;
}

bool UseBackground(Bytes& chaosScreen, std::string_view texturePath) {
  Bytes patched = chaosScreen;
  const auto path = flash::AddStrings(patched, std::span(&texturePath, 1));
  if (!path) {
    return false;
  }
  Bytes image{0x2C};
  flash::AppendNumber(image, *path);
  Append(image, kBackgroundClip);
  Bytes intro(kIntroStart.begin(), kIntroStart.end());
  Append(intro, kMoveToLeft);
  if (!flash::ReplaceInMethod(patched, kIntroStart, kHeroesImage, image) ||
      !flash::ReplaceMethodStart(patched, kIntroStart, intro)) {
    return false;
  }
  chaosScreen = std::move(patched);
  return true;
}

}  // namespace so::game::pause_menu_patch
