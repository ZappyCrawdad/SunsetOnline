// Prueba de los cambios de menús sin abrir el juego (no forma parte del mod):
//   g++ -std=c++20 -Isrc tests/pause_menu_patch_tool.cpp src/game/{flash_file,pause_menu_patch,riot_menu_patch,player_icons_patch}.cpp -o patch
//   ./patch tab pauseshell.gfx salida.gfx
//   ./patch screen multiplayer.gfx salida.gfx
//   ./patch escape riotobjectivecompletemenu.gfx salida.gfx
//   ./patch lobby riotsquadmenu.gfx salida.gfx
//   ./patch arrows map.gfx salida.gfx
//   ./patch dots radar.gfx salida.gfx
#include "game/pause_menu_patch.hpp"
#include "game/player_icons_patch.hpp"
#include "game/riot_menu_patch.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>

namespace {

bool Patch(std::string_view what, so::game::flash::Bytes& bytes) {
  using namespace so::game;
  if (what == "tab") {
    return pause_menu_patch::AddChaosSquadTab(bytes);
  }
  if (what == "screen") {
    return pause_menu_patch::AdaptChaosSquadScreen(bytes) &&
           pause_menu_patch::UseBackground(bytes, "\\ui\\textures\\loading\\e3\\e3loadbunny.texture");
  }
  if (what == "lobby") {
    return riot_menu_patch::UseLobbyKeys(bytes);
  }
  if (what == "arrows") {
    return player_icons_patch::AddMapArrows(bytes);
  }
  if (what == "dots") {
    return player_icons_patch::EnlargeRadarDots(bytes);
  }
  return what == "escape" && riot_menu_patch::CloseWithEscape(bytes);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "uso: patch tab|screen|escape|lobby|arrows|dots entrada.gfx salida.gfx\n";
    return 2;
  }
  std::ifstream input(argv[2], std::ios::binary);
  so::game::flash::Bytes bytes(std::istreambuf_iterator<char>(input), {});
  if (!Patch(argv[1], bytes)) {
    std::cerr << "no se pudo\n";
    return 1;
  }
  std::ofstream(argv[3], std::ios::binary)
      .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
