#include "game/title_menu_patch.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace so::game::title_menu_patch {
namespace {

using flash::Bytes;

// Principio de TitleMenu.UpdatePlayAsData(), en el código de ActionScript 3.
// Con partidas guardadas, la lista es: Continuar, Nueva partida, Cargar partida.
constexpr std::array<uint8_t, 137> kListOriginal{
    0xF1, 0x9F, 0x28, 0xF0, 0x89, 0x04, 0xD0, 0x30, 0xEF, 0x01, 0xEC, 0x28, 0x00, 0x89, 0x04, 0xEF, 0x01, 0xED,
    0x28, 0x01, 0x8C, 0x04, 0xF0, 0x8C, 0x04, 0x5D, 0x0B, 0x4A, 0x0B, 0x00, 0x80, 0x0B, 0xD6, 0xF0, 0x8E, 0x04,
    0xD0, 0x66, 0xF8, 0x09, 0x66, 0x83, 0x01, 0x24, 0x00, 0x0E, 0x58, 0x00, 0x00, 0xF0, 0x90, 0x04, 0xD2, 0x2C,
    0xBB, 0x09, 0xD0, 0x66, 0xDD, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9D, 0x0A, 0x55,
    0x03, 0x4F, 0xB6, 0x10, 0x01, 0xF0, 0x91, 0x04, 0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xDC, 0x09, 0x2C, 0xEB,
    0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x9A, 0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01, 0xF0, 0x92, 0x04,
    0xD2, 0x2C, 0xBB, 0x09, 0xD0, 0x66, 0xE5, 0x09, 0x2C, 0xEB, 0x28, 0x20, 0x2C, 0xDA, 0x0B, 0xD0, 0x66, 0x99,
    0x0A, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01, 0x10, 0x1C, 0x00, 0x00,
};
// playAsList.itemsToShow: cuántas opciones se ven a la vez. De fábrica son 5.
constexpr std::array<uint8_t, 9> kVisibleOriginal{0xD0, 0x66, 0xC8, 0x09, 0x24, 0x05, 0x61, 0xA5, 0x06};
constexpr size_t kVisibleCountIndex = 5;
constexpr size_t kOriginalOptions = 5;

// Dónde coloca el escenario la lista: la posición de playAsList (la que se ve) y de
// list_i, con su nombre detrás. Con varias opciones nuevas la lista no cabe hacia abajo,
// así que la subimos 139 píxeles y la movemos 78 a la derecha, como Sunset Overdrive Reborn.
constexpr size_t kRowsThatFitBelow = 6;
constexpr std::array<uint8_t, 14> kPlaceOriginal{0xC5, 0xFE, 0xBE, 0xFF, 0x5F, 0xBA, 0xE2,
                                                 0x44, 0x77, 0x20, 0xAB, 0x68, 0x46, 0x50};
constexpr std::array<uint8_t, 14> kPlaceHigher{0xC5, 0xFE, 0xBE, 0xFF, 0x5F, 0xBA, 0xE2,
                                               0x44, 0x77, 0x20, 0xB7, 0x98, 0x30, 0x98};
constexpr std::array<std::string_view, 2> kLists{"playAsList", "list_i"};

// Trozos de la función original que volvemos a usar.
constexpr std::span kOriginal{kListOriginal};
constexpr auto kNewList = kOriginal.subspan(25, 8);      // new Array()
constexpr auto kHasSaves = kOriginal.subspan(36, 9);     // saveData.length > 0
constexpr auto kContinue = kOriginal.subspan(52, 25);    // lista.push(Continuar)
constexpr auto kNewGame = kOriginal.subspan(80, 25);     // lista.push(Nueva partida)
constexpr auto kLoadGame = kOriginal.subspan(108, 25);   // lista.push(Cargar partida)
constexpr auto kSkipElse = kOriginal.subspan(133, 4);    // Saltar la parte de "no hay partidas".

void Append(Bytes& out, std::span<const uint8_t> bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

// lista.push({label: Localize(textKey), externMethodName: command, func: null})
void AppendOption(Bytes& out, uint32_t textKey, uint32_t command) {
  constexpr std::array<uint8_t, 8> kLabelAndFindLocalize{0xD2, 0x2C, 0xBB, 0x09, 0x5D, 0x8D, 0x05, 0x2C};
  constexpr std::array<uint8_t, 8> kLocalizeAndCommand{0x46, 0x8D, 0x05, 0x01, 0x2C, 0xEB, 0x28, 0x2C};
  constexpr std::array<uint8_t, 10> kNoFunctionAndPush{0x2C, 0xDA, 0x0B, 0x20, 0x55, 0x03, 0x4F, 0xB6, 0x10, 0x01};
  Append(out, kLabelAndFindLocalize);
  flash::AppendNumber(out, textKey);
  Append(out, kLocalizeAndCommand);
  flash::AppendNumber(out, command);
  Append(out, kNoFunctionAndPush);
}

Bytes BuildList(uint32_t firstString, size_t optionCount) {
  Bytes withSaves;
  Append(withSaves, kContinue);
  for (uint32_t i = 0; i < optionCount; ++i) {
    AppendOption(withSaves, firstString + 2 * i, firstString + 2 * i + 1);
  }
  Append(withSaves, kNewGame);
  Append(withSaves, kLoadGame);
  Append(withSaves, kSkipElse);

  constexpr std::array<uint8_t, 2> kPushScope{0xD0, 0x30};
  constexpr uint8_t kIfNotGreater = 0x0E;
  const auto distance = static_cast<uint32_t>(withSaves.size());
  Bytes code;
  Append(code, kPushScope);
  Append(code, kNewList);
  Append(code, kHasSaves);
  code.push_back(kIfNotGreater);  // Si no hay partidas, salta a la otra lista.
  for (int i = 0; i < 3; ++i) {
    code.push_back(static_cast<uint8_t>(distance >> (8 * i)));
  }
  Append(code, withSaves);
  return code;
}

bool MoveListsUp(Bytes& menu) {
  return std::ranges::all_of(kLists, [&](std::string_view name) {
    Bytes original(kPlaceOriginal.begin(), kPlaceOriginal.end());
    Bytes higher(kPlaceHigher.begin(), kPlaceHigher.end());
    for (Bytes* place : {&original, &higher}) {
      place->insert(place->end(), name.begin(), name.end());
      place->push_back(0);
    }
    return flash::ReplaceBytes(menu, original, higher);
  });
}

}  // namespace

bool AddOptions(Bytes& menu, std::span<const Option> options) {
  const size_t rows = kOriginalOptions + options.size();
  Bytes patched = menu;
  std::vector<std::string_view> texts;
  for (const Option& option : options) {
    texts.push_back(option.textKey);
    texts.push_back(option.command);
  }
  const auto firstString = flash::AddStrings(patched, texts);
  if (!firstString || !flash::ReplaceMethodStart(patched, kListOriginal, BuildList(*firstString, options.size()))) {
    return false;
  }
  if (const auto visible = std::ranges::search(patched, kVisibleOriginal); !visible.empty()) {
    visible[kVisibleCountIndex] = static_cast<uint8_t>(rows);
  }
  if (rows > kRowsThatFitBelow && !MoveListsUp(patched)) {
    return false;
  }
  menu = std::move(patched);
  return true;
}

}  // namespace so::game::title_menu_patch
