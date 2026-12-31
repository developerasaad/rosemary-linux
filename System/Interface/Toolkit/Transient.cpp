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

void Transient::show(bool animated) {
  shown_ = true;
  setVisible(true);
  if (View* view = content()) {
    view->setEnabled(true);
  }
  if (animated) {
    progress_.to(1, appearance().motion.standard);
    animate();
  } else {
    progress_.set(1);
  }
  apply();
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
    progress_.to(0, appearance().motion.snappy);
    animate();
    apply();
  } else {
    progress_.set(0);
    finishHiding();
  }
}

bool Transient::onFrame(Time now) {
  const bool running = progress_.advance(now);
  apply();
  if (!running && !shown_) {
    finishHiding();
  }
  return running;
}

void Transient::apply() {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  if (View* view = content()) {
    view->setOffset({from_.x() * (1 - p), from_.y() * (1 - p)});
    view->setOpacity(p);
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
