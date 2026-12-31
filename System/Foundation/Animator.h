// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one animation primitive of the system, for the interface and the
// compositor.
#pragma once

#include <array>
#include <chrono>
#include <optional>

namespace veyrune::foundation {

// The frame clock that animations advance on.
using Time = std::chrono::steady_clock::time_point;

// How an animated value travels to its target.
struct Curve {
  enum class Kind { Spring, Timed, Emphasized, Eased };

  Kind kind = Kind::Spring;
  // Spring: the period of the spring without damping. Timed: the duration.
  std::chrono::duration<float> period{0.35F};
  // Spring only, from 0.1 to 1; at 1 it does not overshoot.
  float damping = 1.0F;
  // Eased only: the control points x1, y1, x2, y2 of the cubic Bezier from
  // (0, 0) to (1, 1) that gives the value's share for the time's.
  std::array<float, 4> control = {0, 0, 1, 1};

  static constexpr Curve spring(float seconds, float dampingRatio) {
    return {Kind::Spring, std::chrono::duration<float>(seconds), dampingRatio, {}};
  }
  static constexpr Curve timed(float seconds) {
    return {Kind::Timed, std::chrono::duration<float>(seconds), 1.0F, {}};
  }
  // An easing as of CSS's cubic-bezier(). Like the emphasized one, it starts
  // from the value, whatever the velocity.
  static constexpr Curve eased(float seconds, float x1, float y1, float x2, float y2) {
    return {Kind::Eased, std::chrono::duration<float>(seconds), 1.0F, {x1, y1, x2, y2}};
  }
  // Android's emphasized easing: a slow start, then most of the way quickly and a
  // long settle. It starts from rest, whatever the velocity.
  static constexpr Curve emphasized(float seconds) {
    return {Kind::Emphasized, std::chrono::duration<float>(seconds), 1.0F, {}};
  }
};

// A value that is set directly while a finger drags it and travels along a curve
// otherwise. A new target continues from the current value and velocity. It has
// no clock of its own: advance() takes the time of the frame.
class Animator {
 public:
  // The value has arrived once it is within epsilon of the target and slow.
  explicit Animator(float value = 0.0F, float epsilon = 0.5F);

  float value() const { return value_; }
  float velocity() const { return velocity_; }  // units per second
  float target() const { return target_; }
  bool running() const { return running_; }

  // Stops at value.
  void set(float value);
  // Travels to target from the current value and velocity.
  void to(float target, const Curve& curve);
  // As to(), starting with the velocity of a released finger.
  void release(float target, float velocity, const Curve& curve);

  // Moves to where the value is at now; returns whether it is still travelling.
  bool advance(Time now);

 private:
  struct State {
    float value;
    float velocity;
  };
  State sample(float seconds) const;

  float epsilon_;
  float value_;
  float velocity_ = 0.0F;
  float target_;
  bool running_ = false;
  Curve curve_;
  // Where the current travel started.
  float startValue_ = 0.0F;
  float startVelocity_ = 0.0F;
  std::optional<Time> start_;  // unset until the first frame
  std::optional<Time> last_;   // the frame that value_ belongs to
};

}  // namespace veyrune::foundation
