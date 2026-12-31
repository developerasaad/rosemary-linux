// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Gesture recognisers. They see only touch events and the times passed to them,
// so they behave the same on a recorded trace.
#pragma once

#include <chrono>
#include <deque>
#include <optional>

#include "Graphics/Input.h"
#include "include/core/SkPoint.h"

namespace veyrune::toolkit {

using graphics::TouchEvent;
using graphics::TouchPhase;
// A time on the clock of TouchEvent::time.
using Millis = std::chrono::milliseconds;

// The velocity of a finger over its last tenth of a second.
class VelocityTracker {
 public:
  void reset() { samples_.clear(); }
  void add(Millis time, SkPoint position);
  SkPoint velocity() const;  // logical pixels per second

 private:
  struct Sample {
    Millis time;
    SkPoint position;
  };
  std::deque<Sample> samples_;
};

// A touch that is lifted again without moving.
class TapRecognizer {
 public:
  static constexpr float kSlop = 12;

  // True when this event completes a tap.
  bool handle(const TouchEvent& event);
  // A touch is down that may still become a tap.
  bool pressed() const { return id_.has_value(); }
  void cancel() { id_.reset(); }

 private:
  std::optional<int> id_;
  SkPoint start_ = {0, 0};
};

// A touch that stays in place. The owner calls advance() at deadline().
class LongPressRecognizer {
 public:
  explicit LongPressRecognizer(Millis duration = Millis(500)) : duration_(duration) {}

  void handle(const TouchEvent& event);
  std::optional<Millis> deadline() const;
  // True once, when the touch has stayed long enough.
  bool advance(Millis now);

 private:
  Millis duration_;
  std::optional<int> id_;
  SkPoint start_ = {0, 0};
  Millis startTime_{0};
};

enum class Axis { Horizontal, Vertical };

// A drag along one axis, with the velocity it is released with. It gives up when
// the finger first moves across the axis, or against the only direction asked
// for, so that another recogniser can take the touch.
class DragRecognizer {
 public:
  enum class State { Idle, Possible, Dragging, Finished, Failed };

  // direction -1 recognises only drags towards smaller coordinates, 1 only
  // towards larger ones, 0 both.
  explicit DragRecognizer(Axis axis, float slop = 8, int direction = 0)
      : axis_(axis), slop_(slop), direction_(direction) {}

  // The state after the event. Finished is reported for the release of a drag.
  State handle(const TouchEvent& event);
  State state() const { return state_; }
  void reset();
  // Whether this is the touch it started with and has not finished.
  bool follows(int id) const {
    return state_ != State::Idle && state_ != State::Finished && id == id_;
  }
  // Along the axis, since the drag was recognised.
  float translation() const { return translation_; }
  // Along the axis, in logical pixels per second.
  float velocity() const;

 private:
  float along(SkPoint point) const { return axis_ == Axis::Horizontal ? point.x() : point.y(); }
  float across(SkPoint point) const { return axis_ == Axis::Horizontal ? point.y() : point.x(); }

  Axis axis_;
  float slop_;
  int direction_;
  State state_ = State::Idle;
  int id_ = 0;
  SkPoint start_ = {0, 0};
  float origin_ = 0;
  float translation_ = 0;
  VelocityTracker velocity_;
};

enum class EdgeSwipe { None, Home, Switcher };

// The swipe up from the bottom edge: lifted past the threshold it goes home, held
// still past the threshold it opens the switcher. One result per touch.
class EdgeSwipeRecognizer {
 public:
  struct Options {
    float edgeTop = 0;     // touches that start at or below this y take part
    float threshold = 48;  // upward travel that makes it a gesture
    float holdSlop = 8;    // movement that still counts as holding
    Millis hold{220};
  };

  explicit EdgeSwipeRecognizer(Options options) : options_(options) {}
  void setEdgeTop(float edgeTop) { options_.edgeTop = edgeTop; }

  EdgeSwipe handle(const TouchEvent& event);
  // Reports the switcher for a finger that has been still long enough; the owner
  // calls this at deadline().
  EdgeSwipe advance(Millis now);
  std::optional<Millis> deadline() const;
  // How far the finger has travelled upwards, for following it; 0 when idle.
  float travel() const { return id_ ? travel_ : 0; }

 private:
  EdgeSwipe decide(EdgeSwipe result);
  bool held(Millis now) const {
    return travel_ >= options_.threshold && now - anchorTime_ >= options_.hold;
  }

  Options options_;
  std::optional<int> id_;  // unset once decided
  SkPoint start_ = {0, 0};
  SkPoint anchor_ = {0, 0};  // where the finger came to rest
  Millis anchorTime_{0};
  float travel_ = 0;
};

}  // namespace veyrune::toolkit
