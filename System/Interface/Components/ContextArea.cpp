// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/ContextArea.h"

namespace veyrune::toolkit {

void ContextArea::track(const TouchEvent& event) {
  if (event.phase == TouchPhase::Down) {
    if (event.id == kPointerId || !emptyAt(originInSurface() + event.position)) {
      return;  // a mouse asks with its other button
    }
    hold_.press(event);
    if (!hold_.follows(event.id)) {
      return;
    }
    timer_ = after(HoldRecognizer::kHold, [this] {
      timer_.reset();
      if (!hold_.hold()) {
        return;
      }
      if (ViewHost* target = host()) {
        target->claimTouches(*this);
      }
    });
    return;
  }
  if (!hold_.follows(event.id)) {
    return;
  }
  const HoldRecognizer::Outcome outcome = hold_.handle(event);
  if (!hold_.follows(event.id)) {
    timer_.reset();
  }
  if (outcome == HoldRecognizer::Outcome::Menu) {
    // Last, because the request may destroy the view.
    const Request request = request_;
    request(originInSurface() + hold_.start());
  }
}

bool ContextArea::intercept(const TouchEvent& event) {
  track(event);
  return false;
}

EventResult ContextArea::handle(const TouchEvent& event) {
  // Only touches that no child takes, which is empty space, and those claimed
  // once held.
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
