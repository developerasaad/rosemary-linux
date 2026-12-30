// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Damage.h"

#include <cstdint>

#include "include/core/SkRect.h"

namespace veyrune::graphics {

SkISize bufferSize(SkISize logical, int scale120) {
  const auto scaled = [scale120](int length) {
    return static_cast<int>((std::int64_t{length} * scale120 + 60) / 120);
  };
  return {scaled(logical.width()), scaled(logical.height())};
}

SkRegion toBufferRegion(const SkRegion& logical, SkISize logicalSize, SkISize pixels) {
  SkRegion clipped = logical;
  SkRegion result;
  if (!clipped.op(SkIRect::MakeSize(logicalSize), SkRegion::kIntersect_Op)) {
    return result;
  }
  // Exact integer arithmetic; the coordinates are not negative after clipping.
  const auto down = [](int value, int from, int to) {
    return static_cast<int>(std::int64_t{value} * to / from);
  };
  const auto up = [](int value, int from, int to) {
    return static_cast<int>((std::int64_t{value} * to + from - 1) / from);
  };
  const int width = logicalSize.width();
  const int height = logicalSize.height();
  for (SkRegion::Iterator it(clipped); !it.done(); it.next()) {
    const SkIRect& rect = it.rect();
    result.op(SkIRect::MakeLTRB(down(rect.left(), width, pixels.width()),
                                down(rect.top(), height, pixels.height()),
                                up(rect.right(), width, pixels.width()),
                                up(rect.bottom(), height, pixels.height())),
              SkRegion::kUnion_Op);
  }
  return result;
}

SkRegion DamageHistory::repaintFor(const SkRegion& damage, int age, SkISize pixels) {
  SkRegion repaint = damage;
  const auto missed = static_cast<std::size_t>(age > 0 ? age - 1 : 0);
  if (age <= 0 || missed > frames_.size()) {
    repaint.setRect(SkIRect::MakeSize(pixels));
  } else {
    for (std::size_t i = 0; i < missed; ++i) {
      repaint.op(frames_[i], SkRegion::kUnion_Op);
    }
  }
  frames_.push_front(damage);
  if (frames_.size() > kFrames) {
    frames_.pop_back();
  }
  return repaint;
}

}  // namespace veyrune::graphics
