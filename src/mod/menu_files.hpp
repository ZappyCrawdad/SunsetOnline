#pragma once

// Cambios en los menús de Flash cuando el juego los abre.
//
// Cada parte del mod registra qué archivo quiere cambiar y con qué función. Todo
// ocurre en memoria: los archivos del juego no se tocan. Si un cambio falla, el
// juego usa su archivo original.

#include "game/flash_file.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace so::menu_files {

struct Patch {
  std::string file;         // Solo el nombre, sin extensión y en minúsculas: "title".
  std::string description;  // Para el log.
  std::function<bool(game::flash::Bytes&)> apply;
};

void Init(uintptr_t exeBase);
void Tick();

// Se puede llamar desde cualquier hilo. Afecta a las siguientes veces que se abra el archivo.
void Register(Patch patch);

// Llama a `onOpen` cada vez que el juego abre ese archivo, justo antes de mostrar el menú.
// Usar antes del primer Tick.
void Watch(std::string file, void (*onOpen)());

// true si el juego ya abrió ese archivo con nuestro cambio.
bool Applied(const std::string& file);

}  // namespace so::menu_files
