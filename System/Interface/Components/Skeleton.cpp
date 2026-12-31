// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Skeleton.h"

#include "Interface/Toolkit/Shapes.h"

namespace veyrune::toolkit {
namespace {

float widthOf(const Constraints& constraints) {
  return std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
}

}  // namespace

void Skeleton::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const float row = appearance.metrics.rowHeight;
  const SkColor color = appearance.color(ColorRole::SurfaceRaised);
  for (int i = 0; i < rows_; ++i) {
    const float top = static_cast<float>(i) * row;
    fillRect(canvas, SkRect::MakeXYWH(16, top + row / 2 - 12, 24, 24), 12, color);
    fillRect(canvas, SkRect::MakeXYWH(56, top + row / 2 - 14, size().width() * 0.45F, 12), 6,
             color);
    fillRect(canvas, SkRect::MakeXYWH(56, top + row / 2 + 6, size().width() * 0.28F, 8), 4, color);
  }
}

SkSize Skeleton::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  return {widthOf(constraints), static_cast<float>(rows_) * appearance.metrics.rowHeight};
}

}  // namespace veyrune::toolkit
