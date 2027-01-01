// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Gesture recognisers. They see only touch events and the times passed to them,
// so they behave the same on a recorded trace.
#pragma once

#include <chrono>
#include <optional>

#include "Graphics/Input.h"
#include "Graphics/VelocityTracker.h"
#include "include/core/SkPoint.h"

namespace veyrune::toolkit {

using graphics::TouchEvent;
using graphics::TouchPhase;
using graphics::VelocityTracker;
// A time on the clock of TouchEvent::time.
using Millis = std::chrono::milliseconds;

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

// A press on an item that can be held. Lifted where it is after being held, it
// asks for what else the item offers; moved once held, it drags the item. A
// finger that moves before that is scrolling and does neither. A mouse drags as
// soon as it moves, and asks with its other button instead of by holding.
class HoldRecognizer {
 public:
  static constexpr Millis kHold{450};
  static constexpr float kSlop = 12;

  enum class Outcome { None, Drag, Menu };

  // Starts following a press; ignored while another is followed.
  void press(const TouchEvent& event);
  // The press has stayed for kHold: returns whether it is now held.
  bool hold();
  // A later event of the press. Drag and Menu are reported once and end it.
  Outcome handle(const TouchEvent& event);
  bool follows(int id) const { return state_ != State::Idle && id == id_; }
  bool held() const { return state_ == State::Held; }
  // Where the press began, in the coordinates of its events.
  SkPoint start() const { return start_; }
  void reset() { state_ = State::Idle; }

 private:
  enum class State { Idle, Pressed, Held };
  State state_ = State::Idle;
  int id_ = 0;
  SkPoint start_ = {0, 0};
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

}  // namespace veyrune::toolkit
