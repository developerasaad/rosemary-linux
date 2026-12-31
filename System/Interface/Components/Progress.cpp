// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Progress.h"

#include <cmath>

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

float widthOf(const Constraints& constraints) {
  return std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
}

}  // namespace

void ProgressBar::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (!active_) {
    return;
  }
  const float width = size().width();
  const float part = width * 0.3F;
  const float left = phase_ * (width + part) - part;
  canvas.save();
  canvas.clipRect(localBounds());
  fillRect(canvas, SkRect::MakeXYWH(left, 0, part, size().height()), size().height() / 2,
           appearance.color(ColorRole::Accent));
  canvas.restore();
}

bool ProgressBar::onFrame(Time now) {
  if (!active_) {
    return false;
  }
  if (last_ != Time{}) {
    const std::chrono::duration<float> elapsed = now - last_;
    phase_ = std::fmod(phase_ + elapsed.count() / 1.4F, 1.0F);
  }
  last_ = now;
  invalidate();
  return true;
}

void ProgressBar::setActive(bool active) {
  if (active == active_) {
    return;
  }
  active_ = active;
  last_ = Time{};
  invalidate();
  if (active) {
    animate();
  }
}

SkSize ProgressBar::onMeasure(const Constraints& constraints, const Appearance&) {
  return {widthOf(constraints), 3};
}

}  // namespace veyrune::toolkit
