// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The system gestures, as the compositor recognizes them before any client sees
// the touch. They depend only on the points and times they are given, so they
// behave the same on a recorded trace. The thresholds are those of Android's
// gesture navigation, in logical pixels and pixels a second.
#pragma once

#include <chrono>
#include <optional>

#include "Graphics/VelocityTracker.h"
#include "include/core/SkPoint.h"

namespace veyrune::graphics {

// A swipe that starts in the navigation area: up for home, up and hold for
// recents, sideways to switch between windows.
class NavigationGesture {
 public:
  static constexpr float kSlop = 12;
  // Within 15 degrees of the horizontal, the swipe switches windows.
  static constexpr float kSidewaysRatio = 0.27F;
  static constexpr float kHomeTravel = 36;
  static constexpr float kFlingSpeed = 500;
  static constexpr float kSwitchSpeed = 400;
  static constexpr float kSwitchShare = 0.4F;  // of the width
  static constexpr float kPauseSpeed = 100;    // slower than this counts as holding
  static constexpr float kResumeSpeed = 1000;  // faster than this ends a hold
  static constexpr std::chrono::milliseconds kPauseTime{120};
  // With no event at all for this long the finger is resting.
  static constexpr std::chrono::milliseconds kStillTime{250};

  enum class Direction { Undecided, Up, Sideways };
  // Previous is towards the window used before; Next towards the one used after.
  enum class Outcome { Stay, Home, Recents, Previous, Next };

  void begin(SkPoint point, std::chrono::milliseconds time, float width);
  void move(SkPoint point, std::chrono::milliseconds time);
  // True when a hold has just begun, from a slow finger or from none moving.
  bool advance(std::chrono::milliseconds now);
  // When advance() should be asked again if no event arrives.
  std::optional<std::chrono::milliseconds> deadline() const;
  Outcome release(SkPoint point, std::chrono::milliseconds time);

  Direction direction() const { return direction_; }
  bool held() const { return held_; }
  // Where the finger last was.
  SkPoint last() const { return last_; }
  // Sideways travel to the right, and upward travel.
  SkPoint travel() const { return {last_.x() - start_.x(), start_.y() - last_.y()}; }
  // To the right and upwards, a second.
  SkPoint velocity() const;

 private:
  void sample(SkPoint point, std::chrono::milliseconds time);

  SkPoint start_ = {0, 0};
  SkPoint last_ = {0, 0};
  std::chrono::milliseconds lastTime_{0};
  std::optional<std::chrono::milliseconds> slowSince_;
  float width_ = 0;
  Direction direction_ = Direction::Undecided;
  bool held_ = false;
  VelocityTracker velocity_;
};

// A swipe inwards from a side edge. The touch stays with the client until the
// swipe is clearly horizontal.
class BackGesture {
 public:
  static constexpr float kSlop = 9;
  static constexpr float kTrigger = 16;
  // Moving back this far from the furthest point disarms the gesture.
  static constexpr float kRetreat = 32;

  enum class State { Pending, Claimed, Rejected };

  void begin(SkPoint point, bool fromLeft);
  State move(SkPoint point);
  State state() const { return state_; }
  bool fromLeft() const { return fromLeft_; }
  // Whether releasing now goes back.
  bool armed() const;
  // Inward travel, never negative.
  float travel() const { return travel_; }

 private:
  SkPoint start_ = {0, 0};
  bool fromLeft_ = true;
  State state_ = State::Rejected;
  float travel_ = 0;
  float peak_ = 0;
};

}  // namespace veyrune::graphics
