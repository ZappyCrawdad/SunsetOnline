#include "core/instance.hpp"

#include <windows.h>

#include <string>

namespace so::instance {
namespace {

constexpr int kMaxInstances = 8;

// Un "mutex con nombre" es un objeto de Windows que existe mientras algún
// proceso lo tenga abierto. Si al crearlo ya existía, otra copia del juego
// tiene ese número; probamos con el siguiente.
int Claim() {
  for (int number = 1; number <= kMaxInstances; ++number) {
    const std::wstring name = L"Local\\SunsetOnline_Instance_" + std::to_wstring(number);
    HANDLE mutex = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!mutex) {
      continue;
    }
    if (GetLastError() != ERROR_ALREADY_EXISTS) {
      return number;  // No cerramos el handle: así el número sigue reservado.
    }
    CloseHandle(mutex);
  }
  return kMaxInstances + 1;
}

}  // namespace

int Number() {
  static const int number = Claim();
  return number;
}

}  // namespace so::instance
