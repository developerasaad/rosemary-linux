// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/ScreenStack.h"

#include <algorithm>
#include <utility>

#include "Interface/Toolkit/Theme/Appearance.h"

namespace veyrune::toolkit {

View& ScreenStack::show(std::unique_ptr<View> screen, Transition transition) {
  finish();
  leaving_ = current_;
  current_ = &add(std::move(screen));
  // A screen that comes back was disabled as it left.
  current_->setEnabled(true);
  transition_ = transition;
  if (transition == Transition::None || !leaving_) {
    finish();
    return *current_;
  }
  leaving_->setEnabled(false);
  progress_.set(0);
  progress_.to(1, appearance().motion.standard);
  apply();
  animate();
  return *current_;
}

bool ScreenStack::onFrame(Time now) {
  if (!leaving_) {
    return false;
  }
  const bool running = progress_.advance(now);
  apply();
  if (!running) {
    finish();
  }
  return running;
}

void ScreenStack::apply() {
  if (!leaving_ || !current_) {
    return;
  }
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  const float width = size().width();
  SkPoint in = {0, 0};
  SkPoint out = {0, 0};
  float incoming = p;
  float outgoing = 1 - std::min(p * 1.6F, 1.0F);
  switch (transition_) {
    case Transition::Forward:
      in = {width * 0.22F * (1 - p), 0};
      out = {-width * 0.12F * p, 0};
      break;
    case Transition::Back:
      in = {-width * 0.12F * (1 - p), 0};
      out = {width * 0.22F * p, 0};
      break;
    case Transition::Open:
      in = {0, 56 * (1 - p)};
      break;
    case Transition::Close:
      out = {0, 56 * p};
      break;
    case Transition::None:
      incoming = 1;
      outgoing = 0;
      break;
  }
  current_->setOffset(in);
  current_->setOpacity(incoming);
  leaving_->setOffset(out);
  leaving_->setOpacity(outgoing);
}

void ScreenStack::finish() {
  if (leaving_) {
    View* leaving = std::exchange(leaving_, nullptr);
    std::unique_ptr<View> removed = remove(*leaving);
    if (left_) {
      left_(std::move(removed));
    }
  }
  if (current_) {
    current_->setOffset({0, 0});
    current_->setOpacity(1);
  }
}

}  // namespace veyrune::toolkit
