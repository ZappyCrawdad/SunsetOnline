// Prueba del cambio del menú sin abrir el juego (no forma parte del mod):
//   g++ -std=c++20 -Isrc tests/title_menu_patch_tool.cpp src/game/flash_file.cpp src/game/title_menu_patch.cpp -o patch
//   ./patch title.gfx title_nuevo.gfx
#include "game/title_menu_patch.hpp"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "uso: patch entrada.gfx salida.gfx\n";
    return 2;
  }
  std::ifstream input(argv[1], std::ios::binary);
  so::game::flash::Bytes bytes(std::istreambuf_iterator<char>(input), {});
  constexpr std::array options{
      so::game::title_menu_patch::Option{"LOC_ID_PLAY_CHAOS_SQUAD", "PLAY_CHAOS"},
      so::game::title_menu_patch::Option{"SUNSETONLINE_OPEN_WORLD", "PLAY_OPEN_WORLD"},
      so::game::title_menu_patch::Option{"SUNSETONLINE_NIGHT_DEFENSE", "PLAY_NIGHT_DEFENSE"},
  };
  if (!so::game::title_menu_patch::AddOptions(bytes, options)) {
    std::cerr << "no se pudo\n";
    return 1;
  }
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
