// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/ScreenStack.h"

#include <algorithm>
#include <utility>

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {

// Lies between the two screens of a transition: it darkens the one below and
// takes the touches that would reach it. It draws its own translucency rather
// than having the view's opacity, which would need a layer of the whole display.
class ScreenStack::Shade final : public View {
 public:
  void setStrength(float strength) {
    if (strength != strength_) {
      strength_ = strength;
      invalidate();
    }
  }
  EventResult handle(const TouchEvent&) override { return EventResult::Handled; }

  void paint(SkCanvas& canvas, const Appearance&) const override {
    if (strength_ <= 0) {
      return;
    }
    SkPaint paint;
    paint.setColor(SK_ColorBLACK);
    paint.setAlphaf(strength_);
    canvas.drawRect(localBounds(), paint);
  }

 private:
  float strength_ = 0;
};

View& ScreenStack::show(std::unique_ptr<View> screen, Transition transition) {
  finish();
  View* const previous = current_;
  if (previous && transition == Transition::Forward) {
    shade_ = &add(std::make_unique<Shade>());
  }
  current_ = &add(std::move(screen));
  // A screen that comes back was disabled as it left.
  current_->setEnabled(true);
  leaving_ = previous;
  transition_ = transition;
  if (transition == Transition::None || !leaving_) {
    finish();
    return *current_;
  }
  if (transition == Transition::Back) {
    // The screen that leaves is the deeper one: it stays on top.
    std::unique_ptr<View> top = remove(*leaving_);
    shade_ = &add(std::make_unique<Shade>());
    leaving_ = &add(std::move(top));
  }
  leaving_->setEnabled(false);
  progress_.set(0);
  progress_.to(1, motion_.curve);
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
  const bool forward = transition_ == Transition::Forward;
  const float progress = std::clamp(progress_.value(), 0.0F, 1.0F);
  // How far the deeper screen is from its place: 1 past the end, 0 in place.
  const float away = forward ? 1 - progress : progress;
  View& top = forward ? *current_ : *leaving_;
  View& below = forward ? *leaving_ : *current_;
  const float width = size().width();
  top.setOffset({width * away, 0});
  below.setOffset({-width * motion_.parallax * (1 - away), 0});
  if (shade_) {
    shade_->setStrength(motion_.shade * (1 - away));
  }
}

void ScreenStack::finish() {
  if (Shade* shade = std::exchange(shade_, nullptr)) {
    remove(*shade);
  }
  if (leaving_) {
    View* leaving = std::exchange(leaving_, nullptr);
    std::unique_ptr<View> removed = remove(*leaving);
    removed->setOffset({0, 0});
    if (left_) {
      left_(std::move(removed));
    }
  }
  if (current_) {
    current_->setOffset({0, 0});
  }
}

}  // namespace veyrune::toolkit
