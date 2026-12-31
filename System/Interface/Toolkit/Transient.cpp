// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Transient.h"

#include <algorithm>

#include "Interface/Toolkit/Theme/Appearance.h"

namespace veyrune::toolkit {

View& Transient::set(std::unique_ptr<View> content) {
  clearChildren();
  View& added = add(std::move(content));
  apply();
  return added;
}

void Transient::setMotion(Curve show, Curve hide, bool fade) {
  showCurve_ = show;
  hideCurve_ = hide;
  fade_ = fade;
  apply();
}

void Transient::setFrom(SkPoint from) {
  from_ = from;
  apply();
}

void Transient::show(bool animated) {
  shown_ = true;
  setVisible(true);
  if (View* view = content()) {
    view->setEnabled(true);
  }
  if (animated) {
    progress_.to(1, showCurve_.value_or(appearance().motion.standard));
  } else {
    progress_.set(1);
  }
  apply();
  // With nowhere to travel it has arrived.
  if (progress_.running()) {
    animate();
  } else {
    finishShowing();
  }
}

void Transient::hide(bool animated) {
  if (!shown_ && !visible()) {
    return;
  }
  shown_ = false;
  if (View* view = content()) {
    view->setEnabled(false);
  }
  if (animated) {
    progress_.to(0, hideCurve_.value_or(appearance().motion.snappy));
  } else {
    progress_.set(0);
  }
  apply();
  if (progress_.running()) {
    animate();
  } else {
    finishHiding();
  }
}

bool Transient::onFrame(Time now) {
  if (!progress_.running()) {
    return false;
  }
  const bool running = progress_.advance(now);
  apply();
  if (!running) {
    if (shown_) {
      finishShowing();
    } else {
      finishHiding();
    }
  }
  return running;
}

void Transient::apply() {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  if (View* view = content()) {
    view->setOffset({from_.x() * (1 - p), from_.y() * (1 - p)});
    view->setOpacity(fade_ ? p : 1.0F);
  }
}

void Transient::finishShowing() {
  if (arrived_) {
    // Copied, as the callback may replace it.
    const auto arrived = arrived_;
    arrived();
  }
}

void Transient::finishHiding() {
  if (!visible()) {
    return;
  }
  setVisible(false);
  if (hidden_) {
    const auto hidden = hidden_;
    hidden();
  }
}

}  // namespace veyrune::toolkit
