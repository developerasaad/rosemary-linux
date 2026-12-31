// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Animation/Animator.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace veyrune::toolkit {
namespace {

// No travel lasts longer than this, whatever its parameters.
constexpr float kLongest = 10.0F;
constexpr float kShortestPeriod = 0.01F;

}  // namespace

Animator::Animator(float value, float epsilon) : epsilon_(epsilon), value_(value), target_(value) {}

void Animator::set(float value) {
  value_ = value;
  target_ = value;
  velocity_ = 0.0F;
  running_ = false;
  last_.reset();
}

void Animator::to(float target, const Curve& curve) { release(target, velocity_, curve); }

void Animator::release(float target, float velocity, const Curve& curve) {
  target_ = target;
  velocity_ = velocity;
  curve_ = curve;
  startValue_ = value_;
  startVelocity_ = velocity;
  // A running value continues from the frame it was last shown at.
  start_ = last_;
  running_ = value_ != target_ || velocity_ != 0.0F;
  if (!running_) {
    last_.reset();
  }
}

Animator::State Animator::sample(float seconds) const {
  const float period = std::max(curve_.period.count(), kShortestPeriod);
  if (curve_.kind == Curve::Kind::Timed) {
    if (seconds >= period) {
      return {target_, 0.0F};
    }
    // A cubic Hermite spline from the start, with its velocity, to rest at the target.
    const float s = seconds / period;
    const float s2 = s * s;
    const float s3 = s2 * s;
    const float tangent = startVelocity_ * period;
    const float value = (2 * s3 - 3 * s2 + 1) * startValue_ + (s3 - 2 * s2 + s) * tangent +
                        (-2 * s3 + 3 * s2) * target_;
    const float slope = (6 * s2 - 6 * s) * startValue_ + (3 * s2 - 4 * s + 1) * tangent +
                        (-6 * s2 + 6 * s) * target_;
    return {value, slope / period};
  }
  // The closed form of a damped spring, exact for any frame interval.
  const float omega = 2 * std::numbers::pi_v<float> / period;
  const float zeta = std::clamp(curve_.damping, 0.1F, 1.0F);
  const float offset = startValue_ - target_;
  const float decay = std::exp(-zeta * omega * seconds);
  if (zeta >= 1.0F) {
    const float slope = startVelocity_ + omega * offset;
    const float position = offset + slope * seconds;
    return {target_ + position * decay, (slope - omega * position) * decay};
  }
  const float damped = omega * std::sqrt(1 - zeta * zeta);
  const float sine = (startVelocity_ + zeta * omega * offset) / damped;
  const float cosT = std::cos(damped * seconds);
  const float sinT = std::sin(damped * seconds);
  const float position = offset * cosT + sine * sinT;
  const float change = damped * (sine * cosT - offset * sinT);
  return {target_ + position * decay, (change - zeta * omega * position) * decay};
}

bool Animator::advance(Time now) {
  if (!running_) {
    return false;
  }
  if (!start_) {
    start_ = now;
  }
  const float seconds = std::max(std::chrono::duration<float>(now - *start_).count(), 0.0F);
  const State state = sample(seconds);
  value_ = state.value;
  velocity_ = state.velocity;
  last_ = now;
  const bool arrived = std::abs(value_ - target_) < epsilon_ && std::abs(velocity_) < 10 * epsilon_;
  const bool timedOut =
      curve_.kind == Curve::Kind::Timed ? seconds >= curve_.period.count() : seconds >= kLongest;
  if (timedOut || (arrived && curve_.kind == Curve::Kind::Spring)) {
    set(target_);
  }
  return running_;
}

}  // namespace veyrune::toolkit
