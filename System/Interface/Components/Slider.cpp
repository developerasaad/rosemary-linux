// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Slider.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
namespace {

constexpr float kPadding = 16;

}  // namespace

void Slider::setValue(float value) {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  if (drag_.state() != DragRecognizer::State::Dragging && clamped != value_) {
    value_ = clamped;
    invalidate();
  }
}

void Slider::setIcon(sk_sp<SkImage> icon) {
  if (icon != icon_) {
    icon_ = std::move(icon);
    invalidate();
  }
}

void Slider::change(float x) {
  const float value = std::clamp(x / std::max(size().width(), 1.0F), 0.0F, 1.0F);
  if (value == value_ || !enabled()) {
    return;
  }
  value_ = value;
  invalidate();
  if (const auto callback = changed_) {
    callback(value);
  }
}

EventResult Slider::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  const DragRecognizer::State state = drag_.handle(event);
  if (event.phase == TouchPhase::Motion && state == DragRecognizer::State::Dragging) {
    change(event.position.x());
    return EventResult::Captured;
  }
  if (event.phase == TouchPhase::Up && (tap || state == DragRecognizer::State::Finished)) {
    change(event.position.x());
  }
  if (event.phase == TouchPhase::Up || event.phase == TouchPhase::Cancel) {
    if (const auto callback = released_) {
      callback();
    }
  }
  return EventResult::Handled;
}

SkSize Slider::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 240;
  return {width, appearance.metrics.controlHeight};
}

void Slider::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  const float radius = metrics.radiusMedium;
  fillRect(canvas, bounds, radius, appearance.color(ColorRole::SurfaceRaised));
  const int saved = canvas.save();
  canvas.clipPath(continuousRect(bounds, radius), true);
  SkPaint paint;
  paint.setColor(shade(*this, appearance.color(ColorRole::Accent)));
  paint.setAntiAlias(true);
  canvas.drawRect(SkRect::MakeWH(bounds.width() * value_, bounds.height()), paint);
  canvas.restoreToCount(saved);
  drawImage(canvas, icon_,
            SkRect::MakeXYWH(kPadding, (bounds.height() - metrics.iconSmall) / 2, metrics.iconSmall,
                             metrics.iconSmall));
}

Semantics Slider::semantics() const {
  const long percent = std::lround(value_ * 100);
  return {.role = Role::Slider, .label = label_, .value = std::to_string(percent) + " %"};
}

}  // namespace veyrune::toolkit
