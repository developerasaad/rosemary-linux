// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Where the recents cards go: a horizontal row, the most recently used window in
// the middle when it opens and older ones to its left, as on Android.
#pragma once

#include <algorithm>
#include <cmath>

#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

struct RecentsLayout {
  static constexpr float kSpacing = 16;
  static constexpr float kLargestScale = 0.7F;
  // A release faster than this moves one card on, in logical pixels a second.
  static constexpr float kPageSpeed = 400;

  SkISize window = SkISize::MakeEmpty();  // the size of an application window
  SkRect area = SkRect::MakeEmpty();      // where the cards may be

  float scale() const {
    if (window.isEmpty()) {
      return 0;
    }
    return std::min({area.width() / static_cast<float>(window.width()),
                     area.height() / static_cast<float>(window.height()), kLargestScale});
  }
  SkSize card() const {
    return {static_cast<float>(window.width()) * scale(),
            static_cast<float>(window.height()) * scale()};
  }
  float pitch() const { return card().width() + kSpacing; }
  // index counts from the most recently used; scroll grows towards older cards.
  SkRect cardAt(int index, float scroll) const {
    const SkSize size = card();
    const float middle = area.centerX() - static_cast<float>(index) * pitch() + scroll;
    return SkRect::MakeXYWH(middle - size.width() / 2, area.centerY() - size.height() / 2,
                            size.width(), size.height());
  }
  float scrollTo(int index) const { return static_cast<float>(index) * pitch(); }
  float largestScroll(int count) const { return scrollTo(std::max(count - 1, 0)); }
  // The card a release settles on, from the scroll and its velocity.
  int settle(float scroll, float velocity, int count) const {
    if (count <= 0 || pitch() <= 0) {
      return 0;
    }
    float position = scroll / pitch();
    if (velocity >= kPageSpeed) {
      position = std::floor(position) + 1;
    } else if (velocity <= -kPageSpeed) {
      position = std::ceil(position) - 1;
    }
    return std::clamp(static_cast<int>(std::lround(position)), 0, count - 1);
  }
};

}  // namespace veyrune::graphics
