#pragma once

// Decide, mirando la posición dos veces por segundo, si el jugador atravesó el suelo.
// Son solo cuentas, sin tocar el juego, para poder probarlo aparte.

#include <array>
#include <cmath>
#include <optional>

namespace so::fall_rescue {

class FallCheck {
 public:
  using Place = std::array<float, 3>;
  struct Step {
    bool jumped = false;            // Cambió de lugar de golpe, desde `from`.
    Place from{};
    std::optional<Place> returnTo;  // Hay que devolverlo aquí.
  };

  Step Sample(const Place& now) {
    Step step;
    if (last_) {
      const float dropped = (*last_)[1] - now[1];
      step.from = *last_;
      step.jumped = std::hypot(now[0] - step.from[0], now[1] - step.from[1], now[2] - step.from[2]) > kJump;
      falling_ = dropped > kFallingDrop ? falling_ + 1 : 0;
      if (std::abs(dropped) < kStandingDrop && now[1] > kUnderCity) {
        standing_ = now;
      }
      if (now[1] < kUnderCity && falling_ >= kFallingSamples && standing_) {
        step.returnTo = standing_;
        falling_ = 0;
      }
    }
    last_ = now;
    return step;
  }

  void Reset() { *this = {}; }

 private:
  static constexpr float kUnderCity = -40.0F;   // Las calles están cerca de 0.
  static constexpr float kFallingDrop = 2.5F;   // Metros por muestra: baja, y rápido.
  static constexpr float kStandingDrop = 0.05F;  // Apenas cambia de altura: está de pie.
  static constexpr int kFallingSamples = 3;     // Seguidas. Así no cuenta un salto dentro de un sitio profundo.
  static constexpr float kJump = 60.0F;         // En medio segundo: nadie corre tanto.

  std::optional<Place> last_;
  std::optional<Place> standing_;
  int falling_ = 0;
};

}  // namespace so::fall_rescue
