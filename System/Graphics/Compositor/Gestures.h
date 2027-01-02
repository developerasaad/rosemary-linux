// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The system gestures, as the compositor recognizes them before any client sees
// the touch. They depend only on the points and times they are given, so they
// behave the same on a recorded trace. The thresholds follow Android's gesture
// navigation, in logical pixels and pixels a second.
#pragma once

#include <chrono>
#include <deque>
#include <optional>

#include "Graphics/VelocityTracker.h"
#include "include/core/SkPoint.h"

namespace veyrune::graphics {

// A swipe that starts in the navigation area: up for home, up and hold for
// recents, sideways to switch between windows; one that sets out sideways and
// turns clearly upwards is a swipe up. As in Android, a hold is the
// finger slowing: sharply the first time, or coming nearly to rest. It ends only
// when the finger moves off fast again.
class NavigationGesture {
 public:
  static constexpr float kSlop = 12;
  // Within 15 degrees of the horizontal, the swipe switches windows.
  static constexpr float kSidewaysRatio = 0.27F;
  static constexpr float kHomeTravel = 36;
  static constexpr float kFlingSpeed = 500;
  static constexpr float kSwitchSpeed = 400;
  static constexpr float kSwitchShare = 0.4F;  // of the width
  // The upward speed is compared over two windows of this length, one after the
  // other, so that it needs no events while the finger rests.
  static constexpr std::chrono::milliseconds kSpeedWindow{50};
  static constexpr float kRestSpeed = 28.5F;    // nearly at rest
  static constexpr float kSlowingSpeed = 285;   // slow enough for a sharp stop to hold
  static constexpr float kSlowingShare = 0.6F;  // of the speed before, for a sharp stop
  static constexpr float kResumeSpeed = 1400;   // faster than this ends a hold

  enum class Direction { Undecided, Up, Sideways };
  // Previous is towards the window used before; Next towards the one used after.
  enum class Outcome { Stay, Home, Recents, Previous, Next };

  void begin(SkPoint point, std::chrono::milliseconds time, float width);
  void move(SkPoint point, std::chrono::milliseconds time);
  // True when a hold has just begun; for a finger that stopped sending events.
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
  struct Height {
    std::chrono::milliseconds time;
    float y;
  };

  void sample(SkPoint point, std::chrono::milliseconds time);
  bool mayHold() const;
  // Brings held_ up to date with the finger's speed at this time.
  void judge(std::chrono::milliseconds now);
  // How far up the finger went from one time to another, a second.
  float rise(std::chrono::milliseconds from, std::chrono::milliseconds to) const;
  float yAt(std::chrono::milliseconds time) const;

  SkPoint start_ = {0, 0};
  SkPoint last_ = {0, 0};
  std::chrono::milliseconds startTime_{0};
  std::chrono::milliseconds lastTime_{0};
  std::chrono::milliseconds judged_{0};
  std::deque<Height> heights_;  // of the last two windows and one before
  float width_ = 0;
  Direction direction_ = Direction::Undecided;
  bool held_ = false;
  bool everHeld_ = false;
  VelocityTracker velocity_;
};

// A swipe inwards from a side edge. The touch stays with the client until the
// swipe is clearly horizontal; a finger that has not got there within kHoldTime
// holds what is under it instead. Once claimed, releasing goes back while it is
// armed: travel past the trigger arms it; drawing half the way back (kRetreat of
// a long pull), or turning steeply up or down, disarms it; and a short move
// inwards arms it again. The release also goes by the finger's speed: a quick
// flick inwards goes back before the trigger is reached, and a quick flick back
// towards the edge does not.
class BackGesture {
 public:
  // The width at each side where it starts: narrower than Android's 30, as a
  // control here cannot keep a part of the edge for itself.
  static constexpr float kEdgeWidth = 24;
  static constexpr std::chrono::milliseconds kHoldTime{400};
  static constexpr float kSlop = 9;
  static constexpr float kTrigger = 16;
  static constexpr float kRetreat = 32;
  static constexpr float kRearm = 12;
  static constexpr float kFlingTravel = 12;
  static constexpr float kFlingSpeed = 300;
  // A flick has also moved this far, which the jitter of a resting finger has
  // not, however fast.
  static constexpr float kFlickTravel = 9;
  // Disarmed once the finger is this many times further up or down than in, and
  // armed again only once it is back within the smaller one.
  static constexpr float kSteep = 2;
  static constexpr float kLevel = 1.5F;

  enum class State { Pending, Claimed, Rejected };

  void begin(SkPoint point, std::chrono::milliseconds time, bool fromLeft);
  State move(SkPoint point, std::chrono::milliseconds time);
  // The finger lifted: whether that goes back. The gesture is over.
  bool release(std::chrono::milliseconds time);
  // Gives the gesture up, as when another finger joins it.
  void cancel() { state_ = State::Rejected; }

  State state() const { return state_; }
  // Whether its finger has been down too long to go back, and never was going
  // to: it no longer stands in the way of another.
  bool spent(std::chrono::milliseconds now) const {
    return !claimed_ && now - startTime_ >= kHoldTime;
  }
  bool fromLeft() const { return fromLeft_; }
  float startY() const { return start_.y(); }
  // Whether the finger, resting here, would go back by lifting.
  bool armed() const { return state_ == State::Claimed && pulled_ && !steep_; }
  // Inward travel, never negative.
  float travel() const { return travel_; }

 private:
  SkPoint start_ = {0, 0};
  SkPoint last_ = {0, 0};
  std::chrono::milliseconds startTime_{0};
  bool fromLeft_ = true;
  State state_ = State::Rejected;
  float travel_ = 0;
  // The furthest in while pulled, and the furthest out again while not.
  float peak_ = 0;
  float trough_ = 0;
  bool claimed_ = false;
  bool pulled_ = false;
  bool steep_ = false;
  VelocityTracker velocity_;
};

}  // namespace veyrune::graphics
