#pragma once

// La interfaz del juego está hecha con Scaleform (menús de Flash). Los menús
// hablan con el juego mandando un "comando": el hash de un texto y una lista
// de valores. Aquí está lo mínimo para entender esos comandos.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace so::game::scaleform {

// El hash que usa el juego para los comandos (conocido como "djb2").
constexpr uint32_t CommandHash(std::string_view text) {
  uint32_t hash = 0x1505;
  for (char c : text) {
    hash = hash * 33 + static_cast<uint32_t>(static_cast<int32_t>(c));
  }
  return hash;
}
static_assert(CommandHash("startCampaign") == 0x669B2AF3);  // Comprobado en Sunset.exe.

// Un valor de Flash (GFx::Value).
struct Value {
  static constexpr uint32_t kTypeMask = 0x8F;
  static constexpr uint32_t kBool = 2;
  static constexpr uint32_t kInt = 3;
  static constexpr uint32_t kNumber = 5;
  static constexpr uint32_t kString = 6;
  static constexpr uint32_t kManaged = 0x40;  // El texto lo administra Flash: hay un puntero más.

  void* unknown[2] = {};
  void* owner = nullptr;
  uint32_t type = 0;
  uint32_t padding = 0;
  union {
    const char* text = nullptr;
    const char* const* managedText;
    double number;
    int32_t integer;
  };
  uint64_t unknown2 = 0;

  // El texto, o nullptr si este valor no es un texto.
  const char* AsText() const {
    if ((type & kTypeMask) != kString) {
      return nullptr;
    }
    if ((type & kManaged) == 0) {
      return text;
    }
    return managedText ? *managedText : nullptr;
  }

  static Value FromBool(bool boolean) {
    Value value;
    value.type = kBool;
    value.integer = boolean ? 1 : 0;
    return value;
  }

  static Value FromText(const char* text) {
    Value value;
    value.type = kString;
    value.text = text;
    return value;
  }
};
static_assert(offsetof(Value, type) == 0x18);
static_assert(offsetof(Value, text) == 0x20);
static_assert(sizeof(Value) == 0x30);

// Pantalla::ProcessCommand(pantalla, comando, valores, cuántos).
using ProcessCommandFn = void (*)(void* screen, uint32_t command, const Value* args, uint32_t count);

// Llama a una función del menú de Flash de una pantalla: (pantalla, función,
// argumentos, cuántos, resultado, espera, repeticiones, salió bien).
inline constexpr uintptr_t kCallScreenRva = 0x1954400;
using CallScreenFn = bool (*)(void* screen, const char* function, const Value* args, uint32_t count, void* result,
                              float delay, int32_t repeats, bool* succeeded);

// El nombre con el que el juego busca una pantalla (por ejemplo, para cerrarla).
inline const char* ScreenName(void* screen) {
  constexpr size_t kGetNameSlot = 1;
  auto** functions = *static_cast<void***>(screen);
  return reinterpret_cast<const char* (*)(void*)>(functions[kGetNameSlot])(screen);
}

}  // namespace so::game::scaleform
