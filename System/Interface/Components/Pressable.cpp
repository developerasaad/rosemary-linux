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

EventResult Pressable::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (event.phase == TouchPhase::Down) {
    setPressed(true);
  } else if (event.phase != TouchPhase::Motion || !tap_.pressed()) {
    setPressed(false);
  }
  if (tap && enabled() && localBounds().contains(event.position.x(), event.position.y())) {
    // Last, because the callback may destroy the view.
    click();
  }
  return EventResult::Handled;
}

}  // namespace veyrune::toolkit
