#pragma once

// Decide cuándo un jugador recién aparecido ya está de pie sobre el suelo.
// Al empezar la partida, el juego lo suelta a veces antes de que el suelo exista y lo
// atraviesa. Son solo cuentas, sin tocar el juego, para poder probarlo aparte.

#include <array>
#include <cmath>

namespace so::player_guard {

class SpawnSettle {
 public:
  using Place = std::array<float, 3>;
  enum class Result { Waiting, PutBack, Standing, GaveUp };

  void Begin(const Place& spawn) {
    *this = {};
    spawn_ = spawn;
    active_ = true;
  }
  void Stop() { active_ = false; }
  bool Active() const { return active_; }

  // `playing`: la carga terminó y el personaje ya se mueve. Antes de eso flota quieto.
  Result Sample(const Place& now, float dt, bool playing) {
    if (!playing) {
      last_ = now[1];
      return Result::Waiting;
    }
    elapsed_ += dt;
    if (elapsed_ > kPatience) {
      active_ = false;
      return Result::GaveUp;
    }
    if (std::hypot(now[0] - spawn_[0], now[2] - spawn_[2]) > kMovedAway) {
      active_ = false;  // Lo llevaron a otro lugar.
      return Result::Standing;
    }
    if (now[1] < spawn_[1] - kFell) {
      still_ = 0;
      last_ = spawn_[1];
      return Result::PutBack;
    }
    still_ = std::abs(now[1] - last_) < kStillSpeed * dt ? still_ + dt : 0;
    last_ = now[1];
    if (still_ < kStillFor) {
      return Result::Waiting;
    }
    active_ = false;
    return Result::Standing;
  }

 private:
  static constexpr float kFell = 3.0F;        // Metros por debajo de donde apareció.
  static constexpr float kMovedAway = 10.0F;  // En horizontal.
  static constexpr float kStillSpeed = 0.5F;  // Metros por segundo hacia arriba o abajo.
  static constexpr float kStillFor = 0.4F;
  static constexpr float kPatience = 12.0F;

  Place spawn_{};
  float last_ = 0;
  float still_ = 0;
  float elapsed_ = 0;
  bool active_ = false;
};

}  // namespace so::player_guard
