// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/Gestures.h"

#include <algorithm>
#include <cmath>

namespace veyrune::graphics {

void NavigationGesture::begin(SkPoint point, std::chrono::milliseconds time, float width) {
  start_ = last_ = point;
  lastTime_ = time;
  slowSince_.reset();
  width_ = width;
  direction_ = Direction::Undecided;
  held_ = false;
  velocity_.reset();
  velocity_.add(time, point);
}

SkPoint NavigationGesture::velocity() const {
  const SkPoint raw = velocity_.velocity();
  return {raw.x(), -raw.y()};
}

void NavigationGesture::sample(SkPoint point, std::chrono::milliseconds time) {
  last_ = point;
  lastTime_ = time;
  velocity_.add(time, point);
  if (direction_ == Direction::Undecided && SkPoint::Distance(start_, point) > kSlop) {
    const SkPoint moved = travel();
    direction_ = std::abs(moved.y()) <= std::abs(moved.x()) * kSidewaysRatio ? Direction::Sideways
                                                                             : Direction::Up;
  }
}

void NavigationGesture::move(SkPoint point, std::chrono::milliseconds time) {
  sample(point, time);
  const SkPoint speed = velocity();
  const float length = std::hypot(speed.x(), speed.y());
  if (length >= kResumeSpeed) {
    held_ = false;
  }
  if (length >= kPauseSpeed) {
    slowSince_.reset();
  } else if (!slowSince_) {
    slowSince_ = time;
  }
}

bool NavigationGesture::advance(std::chrono::milliseconds now) {
  if (held_ || direction_ != Direction::Up || travel().y() < kHomeTravel) {
    return false;
  }
  const bool slow = slowSince_ && now - *slowSince_ >= kPauseTime;
  const bool still = now - lastTime_ >= kStillTime;
  held_ = slow || still;
  return held_;
}

std::optional<std::chrono::milliseconds> NavigationGesture::deadline() const {
  if (held_ || direction_ != Direction::Up || travel().y() < kHomeTravel) {
    return std::nullopt;
  }
  const std::chrono::milliseconds still = lastTime_ + kStillTime;
  return slowSince_ ? std::min(*slowSince_ + kPauseTime, still) : still;
}

NavigationGesture::Outcome NavigationGesture::release(SkPoint point,
                                                      std::chrono::milliseconds time) {
  // A finger that rested long enough before lifting already chose.
  advance(time);
  sample(point, time);
  const SkPoint moved = travel();
  const SkPoint speed = velocity();
  const Outcome sideways = moved.x() > 0 ? Outcome::Previous : Outcome::Next;
  const bool flungSideways = std::abs(speed.x()) >= kSwitchSpeed;
  const bool withTravel = speed.x() * moved.x() > 0;
  switch (direction_) {
    case Direction::Undecided:
      return Outcome::Stay;
    case Direction::Sideways:
      if (flungSideways) {
        return withTravel ? sideways : Outcome::Stay;
      }
      return std::abs(moved.x()) > kSwitchShare * width_ ? sideways : Outcome::Stay;
    case Direction::Up:
      break;
  }
  if (held_ && speed.y() < kFlingSpeed) {
    return Outcome::Recents;
  }
  if (flungSideways && withTravel && std::abs(speed.x()) > std::abs(speed.y())) {
    return sideways;
  }
  if (speed.y() >= kFlingSpeed) {
    return Outcome::Home;
  }
  if (speed.y() <= -kFlingSpeed) {
    return Outcome::Stay;
  }
  return moved.y() >= kHomeTravel ? Outcome::Home : Outcome::Stay;
}

void BackGesture::begin(SkPoint point, bool fromLeft) {
  start_ = point;
  fromLeft_ = fromLeft;
  state_ = State::Pending;
  travel_ = 0;
  peak_ = 0;
}

BackGesture::State BackGesture::move(SkPoint point) {
  if (state_ == State::Rejected) {
    return state_;
  }
  const float inward = fromLeft_ ? point.x() - start_.x() : start_.x() - point.x();
  const float across = std::abs(point.y() - start_.y());
  if (state_ == State::Pending) {
    // A scroll that starts at the edge stays with the client.
    if (across > kSlop && across >= std::abs(inward)) {
      state_ = State::Rejected;
      return state_;
    }
    if (inward > kSlop && inward > across) {
      state_ = State::Claimed;
    }
  }
  travel_ = std::max(inward, 0.0F);
  peak_ = std::max(peak_, travel_);
  return state_;
}

bool BackGesture::armed() const {
  return state_ == State::Claimed && travel_ >= kTrigger && travel_ > peak_ - kRetreat;
}

}  // namespace veyrune::graphics
