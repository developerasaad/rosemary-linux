// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Pressable.h"

namespace veyrune::toolkit {

void Pressable::setPressed(bool pressed) {
  if (pressed == pressed_) {
    return;
  }
  pressed_ = pressed;
  press_.to(pressed ? 1.0F : 0.0F, appearance().motion.snappy);
  invalidate();
  animate();
}

bool Pressable::onFrame(Time now) {
  const bool more = press_.advance(now);
  invalidate();
  return more;
}

void Pressable::click() {
  if (const auto callback = clicked_) {
    callback();
  }
}

bool Pressable::contextRequested(SkPoint point) {
  if (!menu_ || !enabled()) {
    return false;
  }
  const auto callback = menu_;
  callback(originInSurface() + point);
  return true;
}

EventResult Pressable::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (event.phase == TouchPhase::Down) {
    setPressed(true);
    if ((menu_ || drag_) && enabled()) {
      hold_.press(event);
      if (event.id != kPointerId) {
        holdTimer_ = after(HoldRecognizer::kHold, [this] {
          holdTimer_.reset();
          if (!hold_.hold()) {
            return;
          }
          // The release that follows is not a tap, and nothing above scrolls
          // what is held.
          tap_.cancel();
          invalidate();
          if (ViewHost* target = host()) {
            target->claimTouches(*this);
          }
        });
      }
    }
    // A mouse drags at once, so what scrolls must not take it first.
    return drag_ && event.id == kPointerId ? EventResult::Captured : EventResult::Handled;
  }

  if (hold_.follows(event.id)) {
    const bool held = hold_.held();
    const HoldRecognizer::Outcome outcome = hold_.handle(event);
    if (!hold_.follows(event.id)) {
      holdTimer_.reset();
    }
    if (outcome == HoldRecognizer::Outcome::Drag && drag_ && enabled()) {
      tap_.cancel();
      setPressed(false);
      // Last, as the callback may change the tree.
      const auto callback = drag_;
      callback(event.id);
      return EventResult::Captured;
    }
    if (outcome == HoldRecognizer::Outcome::Menu) {
      setPressed(false);
      if (const auto callback = menu_; callback && enabled()) {
        // Last, because the callback may destroy the view.
        callback(originInSurface() + hold_.start());
      }
      return EventResult::Handled;
    }
    if (held && event.phase == TouchPhase::Motion) {
      return EventResult::Captured;
    }
  }

  if (event.phase != TouchPhase::Motion || (!tap_.pressed() && !hold_.held())) {
    setPressed(false);
  }
  if (tap && enabled() && localBounds().contains(event.position.x(), event.position.y())) {
    // Last, because the callback may destroy the view.
    click();
  }
  return EventResult::Handled;
}

}  // namespace veyrune::toolkit
