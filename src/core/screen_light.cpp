#include "core/screen_light.hpp"

#include <windows.h>

#include <array>
#include <cstdint>

namespace so::screen_light {
namespace {

constexpr int kColumns = 32;
constexpr int kRows = 18;

// Copia la pantalla encogida a unos pocos puntos y promedia sus colores.
std::optional<int> AverageOf(HDC screen, HDC small, const RECT& area) {
  SetStretchBltMode(small, HALFTONE);
  if (!StretchBlt(small, 0, 0, kColumns, kRows, screen, area.left, area.top, area.right - area.left, area.bottom - area.top,
                  SRCCOPY)) {
    return std::nullopt;
  }
  int total = 0;
  for (int y = 0; y < kRows; ++y) {
    for (int x = 0; x < kColumns; ++x) {
      const COLORREF color = GetPixel(small, x, y);
      total += (GetRValue(color) + GetGValue(color) + GetBValue(color)) / 3;
    }
  }
  return total / (kColumns * kRows);
}

}  // namespace

std::optional<int> Average() {
  const HWND window = GetForegroundWindow();
  DWORD process = 0;
  GetWindowThreadProcessId(window, &process);
  RECT area{};
  if (process != GetCurrentProcessId() || !GetClientRect(window, &area) || area.right <= 0 || area.bottom <= 0) {
    return std::nullopt;
  }
  MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&area), 2);

  std::optional<int> light;
  const HDC screen = GetDC(nullptr);
  const HDC small = CreateCompatibleDC(screen);
  const HBITMAP bitmap = CreateCompatibleBitmap(screen, kColumns, kRows);
  if (small && bitmap) {
    const HGDIOBJ previous = SelectObject(small, bitmap);
    light = AverageOf(screen, small, area);
    SelectObject(small, previous);
  }
  DeleteObject(bitmap);
  DeleteDC(small);
  ReleaseDC(nullptr, screen);
  return light;
}

}  // namespace so::screen_light
