// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/Gestures.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace veyrune::graphics {

void NavigationGesture::begin(SkPoint point, std::chrono::milliseconds time, float width) {
  start_ = last_ = point;
  startTime_ = lastTime_ = judged_ = time;
  heights_.clear();
  heights_.push_back({time, point.y()});
  width_ = width;
  direction_ = Direction::Undecided;
  held_ = false;
  everHeld_ = false;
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
  heights_.push_back({time, point.y()});
  // The oldest one kept is at or before the start of the earlier window.
  while (heights_.size() > 2 && time - heights_[1].time >= 2 * kSpeedWindow) {
    heights_.pop_front();
  }
  if (direction_ == Direction::Undecided && SkPoint::Distance(start_, point) > kSlop) {
    const SkPoint moved = travel();
    direction_ = std::abs(moved.y()) <= std::abs(moved.x()) * kSidewaysRatio ? Direction::Sideways
                                                                             : Direction::Up;
  }
  // A thumb's arc may set out sideways: once it is clearly upwards, it is a
  // swipe up after all.
  if (direction_ == Direction::Sideways && travel().y() >= kHomeTravel &&
      travel().y() > std::abs(travel().x())) {
    direction_ = Direction::Up;
  }
}

bool NavigationGesture::mayHold() const {
  return direction_ == Direction::Up && travel().y() >= kHomeTravel;
}

float NavigationGesture::yAt(std::chrono::milliseconds time) const {
  // Straight between the samples; still before the first and after the last.
  for (std::size_t i = 1; i < heights_.size(); ++i) {
    const Height& from = heights_[i - 1];
    const Height& to = heights_[i];
    if (time < to.time) {
      if (time <= from.time) {
        return from.y;
      }
      const float part = static_cast<float>((time - from.time).count()) /
                         static_cast<float>((to.time - from.time).count());
      return from.y + (to.y - from.y) * part;
    }
  }
  return heights_.back().y;
}

float NavigationGesture::rise(std::chrono::milliseconds from, std::chrono::milliseconds to) const {
  return (yAt(from) - yAt(to)) * 1000.0F / static_cast<float>((to - from).count());
}

void NavigationGesture::judge(std::chrono::milliseconds now) {
  judged_ = now;
  // Back down below the travel that a hold needs, it is over.
  held_ = held_ && mayHold();
  // Both windows must lie within the gesture.
  if (now - startTime_ < 2 * kSpeedWindow) {
    return;
  }
  const float recent = rise(now - kSpeedWindow, now);
  const float before = rise(now - 2 * kSpeedWindow, now - kSpeedWindow);
  const float speed = std::abs(recent);
  if (held_) {
    held_ = speed < kResumeSpeed || std::abs(before) < kResumeSpeed;
    return;
  }
  // Turning round is not stopping.
  if (!mayHold() || (recent < 0) != (before < 0)) {
    return;
  }
  const bool rests = speed < kRestSpeed && std::abs(before) < kRestSpeed;
  const bool stops =
      !everHeld_ && speed < kSlowingSpeed && speed < std::abs(before) * kSlowingShare;
  held_ = rests || stops;
  everHeld_ = everHeld_ || held_;
}

void NavigationGesture::move(SkPoint point, std::chrono::milliseconds time) {
  sample(point, time);
  judge(time);
}

bool NavigationGesture::advance(std::chrono::milliseconds now) {
  if (held_) {
    return false;
  }
  judge(now);
  return held_;
}

std::optional<std::chrono::milliseconds> NavigationGesture::deadline() const {
  if (held_ || !mayHold()) {
    return std::nullopt;
  }
  // With no more events the windows change as the finger's last move leaves
  // them; after two of them nothing more can.
  for (const auto passed : {1, 2}) {
    const std::chrono::milliseconds at =
        std::max(lastTime_ + passed * kSpeedWindow, startTime_ + 2 * kSpeedWindow);
    if (at > judged_) {
      return at;
    }
  }
  return std::nullopt;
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
  if (speed.y() <= -kFlingSpeed) {
    return Outcome::Stay;
  }
  if (held_ && moved.y() >= kHomeTravel && speed.y() < kFlingSpeed) {
    return Outcome::Recents;
  }
  if (flungSideways && withTravel && std::abs(speed.x()) > std::abs(speed.y())) {
    return sideways;
  }
  if (speed.y() >= kFlingSpeed) {
    return Outcome::Home;
  }
  return moved.y() >= kHomeTravel ? Outcome::Home : Outcome::Stay;
}

void BackGesture::begin(SkPoint point, std::chrono::milliseconds time, bool fromLeft) {
  start_ = last_ = point;
  startTime_ = time;
  fromLeft_ = fromLeft;
  state_ = State::Pending;
  travel_ = 0;
  peak_ = 0;
  trough_ = 0;
  claimed_ = false;
  pulled_ = false;
  steep_ = false;
  velocity_.reset();
  velocity_.add(time, point);
}

BackGesture::State BackGesture::move(SkPoint point, std::chrono::milliseconds time) {
  if (state_ == State::Rejected) {
    return state_;
  }
  const float inward = fromLeft_ ? point.x() - start_.x() : start_.x() - point.x();
  const float across = std::abs(point.y() - start_.y());
  if (state_ == State::Pending) {
    // A finger that rested holds what is there, and a scroll that starts at the
    // edge stays with the client.
    if (spent(time) || (across > kSlop && across >= std::abs(inward))) {
      state_ = State::Rejected;
      return state_;
    }
    if (inward > kSlop && inward > across) {
      state_ = State::Claimed;
      claimed_ = true;
    }
  }
  last_ = point;
  velocity_.add(time, point);
  travel_ = std::max(inward, 0.0F);
  if (state_ != State::Claimed) {
    return state_;
  }
  if (pulled_) {
    peak_ = std::max(peak_, travel_);
    if (peak_ - travel_ >= std::min(kRetreat, peak_ / 2)) {
      pulled_ = false;
      trough_ = travel_;
    }
  } else {
    trough_ = std::min(trough_, travel_);
    if (travel_ >= kTrigger && travel_ - trough_ >= kRearm) {
      pulled_ = true;
      peak_ = travel_;
    }
  }
  steep_ = across > travel_ * (steep_ ? kLevel : kSteep);
  return state_;
}

bool BackGesture::release(std::chrono::milliseconds time) {
  if (std::exchange(state_, State::Rejected) != State::Claimed || steep_) {
    return false;
  }
  // A finger that rested before it lifted has no speed left.
  velocity_.add(time, last_);
  const SkPoint speed = velocity_.velocity();
  const float inward = fromLeft_ ? speed.x() : -speed.x();
  const bool flung = std::abs(inward) >= kFlingSpeed && std::abs(inward) >= std::abs(speed.y()) &&
                     std::abs(velocity_.travel().x()) >= kFlickTravel;
  if (pulled_) {
    return !(flung && inward < 0);
  }
  return flung && inward > 0 && travel_ - trough_ >= kFlingTravel;
}

}  // namespace veyrune::graphics
