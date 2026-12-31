// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Foundation/Animator.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace veyrune::foundation {
namespace {

// No travel lasts longer than this, whatever its parameters.
constexpr float kLongest = 10.0F;
constexpr float kShortestPeriod = 0.01F;

// The two cubic segments of the emphasized path, as x1, y1, x2, y2, x3, y3 from
// the end of the one before.
constexpr float kJoinX = 0.166666F;
constexpr float kJoinY = 0.4F;

float bezier(float t, float p0, float p1, float p2, float p3) {
  const float u = 1 - t;
  return u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3;
}

// The eased fraction of a cubic Bezier from (0, 0) to (1, 1) at the time
// fraction x.
float eased(const std::array<float, 4>& control, float x) {
  // The ends exactly: bisection only comes near them.
  if (x <= 0 || x >= 1) {
    return x <= 0 ? 0.0F : 1.0F;
  }
  float low = 0;
  float high = 1;
  // x rises with t, so the parameter of x is found by bisection.
  for (int i = 0; i < 24; ++i) {
    const float middle = (low + high) / 2;
    (bezier(middle, 0.0F, control[0], control[2], 1.0F) < x ? low : high) = middle;
  }
  return bezier((low + high) / 2, 0.0F, control[1], control[3], 1.0F);
}

// The eased fraction at the time fraction x, both from 0 to 1.
float emphasized(float x) {
  const bool first = x <= kJoinX;
  const float x0 = first ? 0.0F : kJoinX;
  const float x1 = first ? 0.05F : 0.208333F;
  const float x2 = first ? 0.133333F : 0.25F;
  const float x3 = first ? kJoinX : 1.0F;
  float low = 0;
  float high = 1;
  // x rises with t, so the parameter of x is found by bisection.
  for (int i = 0; i < 24; ++i) {
    const float middle = (low + high) / 2;
    (bezier(middle, x0, x1, x2, x3) < x ? low : high) = middle;
  }
  const float t = (low + high) / 2;
  return first ? bezier(t, 0.0F, 0.0F, 0.06F, kJoinY) : bezier(t, kJoinY, 0.82F, 1.0F, 1.0F);
}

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
  if (curve_.kind == Curve::Kind::Emphasized || curve_.kind == Curve::Kind::Eased) {
    if (seconds >= period) {
      return {target_, 0.0F};
    }
    const auto share = [this](float at) {
      return curve_.kind == Curve::Kind::Eased ? eased(curve_.control, at) : emphasized(at);
    };
    constexpr float kStep = 0.001F;
    const float x = seconds / period;
    const float distance = target_ - startValue_;
    const float slope =
        (share(std::min(x + kStep, 1.0F)) - share(std::max(x - kStep, 0.0F))) / (2 * kStep);
    return {startValue_ + distance * share(x), distance * slope / period};
  }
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
      curve_.kind == Curve::Kind::Spring ? seconds >= kLongest : seconds >= curve_.period.count();
  if (timedOut || (arrived && curve_.kind == Curve::Kind::Spring)) {
    set(target_);
  }
  return running_;
}

}  // namespace veyrune::foundation
