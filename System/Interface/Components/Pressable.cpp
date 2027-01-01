// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Pressable.h"

#include <chrono>

namespace veyrune::toolkit {
namespace {

// As Android's long press.
constexpr auto kLongPress = std::chrono::milliseconds(450);

}  // namespace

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
  if (!held_ || !enabled()) {
    return false;
  }
  const auto callback = held_;
  callback(originInSurface() + point);
  return true;
}

EventResult Pressable::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (event.phase == TouchPhase::Down) {
    setPressed(true);
    if (held_ && enabled()) {
      longPress_ = after(kLongPress, [this, at = originInSurface() + event.position] {
        longPress_.reset();
        if (!tap_.pressed()) {
          return;
        }
        // The release that follows is not a tap.
        tap_.cancel();
        setPressed(false);
        // Last, because the callback may destroy the view.
        const auto callback = held_;
        callback(at);
      });
    }
  } else if (event.phase != TouchPhase::Motion || !tap_.pressed()) {
    setPressed(false);
    longPress_.reset();
  }
  if (tap && enabled() && localBounds().contains(event.position.x(), event.position.y())) {
    // Last, because the callback may destroy the view.
    click();
  }
  return EventResult::Handled;
}

}  // namespace veyrune::toolkit
