// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Switch.h"

#include <algorithm>

#include "Interface/Components/PressEffect.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {

void Switch::setOn(bool on) {
  const float end = on ? 1.0F : 0.0F;
  const bool travel = shown_ && on != on_ && host();
  shown_ = true;
  on_ = on;
  if (travel) {
    knob_.to(end, appearance().motion.snappy);
    animate();
  } else if (!knob_.running() || knob_.target() != end) {
    knob_.set(end);
  }
  invalidate();
}

bool Switch::onFrame(Time now) {
  const bool pressing = Pressable::onFrame(now);
  const bool travelling = knob_.running() && knob_.advance(now);
  invalidate();
  return pressing || travelling;
}

void Switch::click() {
  if (const auto callback = toggled_) {
    callback(!on_);
  }
}

SkSize Switch::onMeasure(const Constraints&, const Appearance& appearance) {
  return {kSwitchWidth, appearance.metrics.minTouch};
}

void Switch::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const SkRect box =
      SkRect::MakeXYWH((size().width() - kSwitchWidth) / 2, (size().height() - kSwitchHeight) / 2,
                       kSwitchWidth, kSwitchHeight);
  const int saved = canvas.save();
  press(canvas, *this, appearance, pressDepth());
  if (!enabled()) {
    canvas.saveLayerAlphaf(nullptr, kDisabled);
  }
  drawSwitch(canvas, box, knob_.value(), appearance);
  canvas.restoreToCount(saved);
}

Semantics Switch::semantics() const {
  return {.role = Role::Toggle, .label = label_, .checked = on_};
}

}  // namespace veyrune::toolkit
