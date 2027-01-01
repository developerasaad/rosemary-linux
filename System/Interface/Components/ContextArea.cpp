// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/ContextArea.h"

#include <chrono>
#include <cmath>

namespace veyrune::toolkit {
namespace {

// As Pressable's.
constexpr auto kLongPress = std::chrono::milliseconds(450);
constexpr float kSlop = 12;

}  // namespace

void ContextArea::track(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    const SkPoint at = originInSurface() + event.position;
    if (!finger_ && emptyAt(at)) {
      finger_ = event.id;
      start_ = event.position;
      timer_ = after(kLongPress, [this, at] {
        timer_.reset();
        finger_.reset();
        // The release that follows is neither a tap nor a swipe.
        if (ViewHost* target = host()) {
          target->cancelTouches(*this);
        }
        // Last, because the request may destroy the view.
        const Request request = request_;
        request(at);
      });
    }
    return;
  }
  if (finger_ != event.id) {
    return;
  }
  const SkPoint moved = event.position - start_;
  if (event.phase != TouchPhase::Motion || std::hypot(moved.x(), moved.y()) > kSlop) {
    finger_.reset();
    timer_.reset();
  }
}

bool ContextArea::intercept(const TouchEvent& event) {
  track(event);
  return false;
}

EventResult ContextArea::handle(const TouchEvent& event) {
  // Only touches that no child takes: empty space.
  track(event);
  return EventResult::Handled;
}

bool ContextArea::contextRequested(SkPoint point) {
  const SkPoint at = originInSurface() + point;
  if (!emptyAt(at)) {
    return false;
  }
  const Request request = request_;
  request(at);
  return true;
}

}  // namespace veyrune::toolkit
