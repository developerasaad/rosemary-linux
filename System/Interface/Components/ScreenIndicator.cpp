// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/ScreenIndicator.h"

#include <algorithm>
#include <string>

#include "Interface/Toolkit/Shapes.h"

namespace veyrune::toolkit {

void ScreenIndicator::setScreens(int current, int count) {
  if (current != current_ || count != count_) {
    const bool resized = count != count_;
    current_ = current;
    count_ = count;
    invalidate();
    if (resized) {
      requestLayout();
    }
  }
}
SkSize ScreenIndicator::onMeasure(const Constraints&, const Appearance& appearance) {
  const float grid = appearance.metrics.grid;
  return {static_cast<float>(std::max(count_, 0)) * 2 * grid + grid, 2 * grid};
}

void ScreenIndicator::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (count_ < 2) {
    return;
  }
  const float grid = appearance.metrics.grid;
  const float middle = size().height() / 2;
  // The current screen is a short bar, the others dots.
  float x = (size().width() - static_cast<float>(count_) * 2 * grid) / 2;
  for (int i = 0; i < count_; ++i) {
    const bool here = i == current_;
    const float width = here ? 2 * grid : grid;
    const float left = here ? x : x + grid / 2;
    fillRect(canvas, SkRect::MakeXYWH(left, middle - grid / 2, width - 2, grid - 2), grid,
             appearance.color(here ? ColorRole::Accent : ColorRole::Separator));
    x += 2 * grid;
  }
}

Semantics ScreenIndicator::semantics() const {
  if (count_ < 2) {
    return {};
  }
  return {.role = Role::Text,
          .label = "Screen " + std::to_string(current_ + 1) + " of " + std::to_string(count_)};
}

}  // namespace veyrune::toolkit
