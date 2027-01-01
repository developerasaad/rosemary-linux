// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Input.h"

#include <cmath>

namespace veyrune::toolkit {
bool TapRecognizer::handle(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    if (!id_) {
      id_ = event.id;
      start_ = event.position;
    }
    return false;
  }
  if (id_ != event.id) {
    return false;
  }
  const bool moved = SkPoint::Distance(start_, event.position) > kSlop;
  if (event.phase == TouchPhase::Motion && !moved) {
    return false;
  }
  id_.reset();
  return event.phase == TouchPhase::Up && !moved;
}

void LongPressRecognizer::handle(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    if (!id_) {
      id_ = event.id;
      start_ = event.position;
      startTime_ = event.time;
    }
    return;
  }
  if (id_ == event.id && (event.phase != TouchPhase::Motion ||
                          SkPoint::Distance(start_, event.position) > TapRecognizer::kSlop)) {
    id_.reset();
  }
}

std::optional<Millis> LongPressRecognizer::deadline() const {
  if (!id_) {
    return std::nullopt;
  }
  return startTime_ + duration_;
}

bool LongPressRecognizer::advance(Millis now) {
  if (!id_ || now < startTime_ + duration_) {
    return false;
  }
  id_.reset();
  return true;
}

void HoldRecognizer::press(const TouchEvent& event) {
  if (state_ == State::Idle) {
    state_ = State::Pressed;
    id_ = event.id;
    start_ = event.position;
  }
}

bool HoldRecognizer::hold() {
  // A mouse that rests with its button down is still clicking.
  if (state_ != State::Pressed || id_ == graphics::kPointerId) {
    return false;
  }
  state_ = State::Held;
  return true;
}

HoldRecognizer::Outcome HoldRecognizer::handle(const TouchEvent& event) {
  if (!follows(event.id) || event.phase == TouchPhase::Down) {
    return Outcome::None;
  }
  const State state = state_;
  if (event.phase == TouchPhase::Motion) {
    if (SkPoint::Distance(start_, event.position) <= kSlop) {
      return Outcome::None;
    }
    state_ = State::Idle;
    return state == State::Held || id_ == graphics::kPointerId ? Outcome::Drag : Outcome::None;
  }
  state_ = State::Idle;
  return event.phase == TouchPhase::Up && state == State::Held ? Outcome::Menu : Outcome::None;
}

void DragRecognizer::reset() {
  state_ = State::Idle;
  translation_ = 0;
  velocity_.reset();
}

float DragRecognizer::velocity() const { return along(velocity_.velocity()); }

DragRecognizer::State DragRecognizer::handle(const TouchEvent& event) {
  const bool active = state_ == State::Possible || state_ == State::Dragging;
  if (event.phase == TouchPhase::Down) {
    if (!active || event.id == id_) {
      reset();
      state_ = State::Possible;
      id_ = event.id;
      start_ = event.position;
      velocity_.add(event.time, event.position);
    }
    return state_;
  }
  if (!active || event.id != id_) {
    return state_;
  }
  if (event.phase == TouchPhase::Cancel) {
    state_ = State::Failed;
    return state_;
  }
  velocity_.add(event.time, event.position);
  if (state_ == State::Possible) {
    const float forward = along(event.position) - along(start_);
    const float cross = std::abs(across(event.position) - across(start_));
    if (std::abs(forward) > slop_ && std::abs(forward) >= cross) {
      const bool wrongWay = static_cast<float>(direction_) * forward < 0;
      state_ = wrongWay ? State::Failed : State::Dragging;
      origin_ = along(event.position);
    } else if (cross > slop_) {
      state_ = State::Failed;
    }
  }
  if (state_ == State::Dragging) {
    translation_ = along(event.position) - origin_;
  }
  if (event.phase == TouchPhase::Up) {
    state_ = state_ == State::Dragging ? State::Finished : State::Failed;
  }
  return state_;
}

}  // namespace veyrune::toolkit
