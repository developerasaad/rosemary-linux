// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/FrameScheduler.h"

#include <utility>

namespace veyrune::graphics {

void FrameScheduler::resize(SkISize size) {
  size_ = size;
  damage_.setEmpty();
  damageAll();
}

void FrameScheduler::damage(const SkIRect& rect) {
  SkIRect clipped = rect;
  if (!clipped.intersect(SkIRect::MakeSize(size_))) {
    return;
  }
  damage_.op(clipped, SkRegion::kUnion_Op);
  if (damage_.computeRegionComplexity() > kMaxComplexity) {
    const SkIRect bounds = damage_.getBounds();
    damage_.setRect(bounds);
  }
}

SkRegion FrameScheduler::takeDamage() { return std::exchange(damage_, SkRegion()); }

}  // namespace veyrune::graphics
