// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Shapes.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"

namespace veyrune::toolkit {
namespace {

// The corner starts this much further out than its radius, and its control
// points stay close to the sides, so that the curvature rises gradually.
constexpr float kReach = 1.3F;
constexpr float kControl = 0.3F;

}  // namespace

SkPath continuousRect(const SkRect& rect, float radius) {
  SkPathBuilder path;
  const float half = std::min(rect.width(), rect.height()) / 2;
  if (radius <= 0) {
    path.addRect(rect);
  } else if (radius * kReach >= half) {
    path.addRRect(SkRRect::MakeRectXY(rect, std::min(radius, half), std::min(radius, half)));
  } else {
    const float reach = radius * kReach;
    const float hold = reach * kControl;
    const float l = rect.left();
    const float t = rect.top();
    const float r = rect.right();
    const float b = rect.bottom();
    path.moveTo(l + reach, t);
    path.lineTo(r - reach, t);
    path.cubicTo(r - hold, t, r, t + hold, r, t + reach);
    path.lineTo(r, b - reach);
    path.cubicTo(r, b - hold, r - hold, b, r - reach, b);
    path.lineTo(l + reach, b);
    path.cubicTo(l + hold, b, l, b - hold, l, b - reach);
    path.lineTo(l, t + reach);
    path.cubicTo(l, t + hold, l + hold, t, l + reach, t);
    path.close();
  }
  return path.detach();
}

void fillRect(SkCanvas& canvas, const SkRect& rect, float radius, SkColor color) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(color);
  canvas.drawPath(continuousRect(rect, radius), paint);
}

void strokeRect(SkCanvas& canvas, const SkRect& rect, float radius, SkColor color, float width) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  paint.setColor(color);
  // Inside the rectangle, so that nothing is painted beyond it.
  canvas.drawPath(continuousRect(rect.makeInset(width / 2, width / 2), radius), paint);
}

SkColor withAlpha(SkColor color, float alpha) {
  const float scaled = static_cast<float>(SkColorGetA(color)) * std::clamp(alpha, 0.0F, 1.0F);
  return SkColorSetA(color, static_cast<U8CPU>(std::lround(scaled)));
}

SkColor mixColors(SkColor from, SkColor to, float part) {
  const auto channel = [part](U8CPU a, U8CPU b) {
    const float mixed =
        static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * part;
    return static_cast<U8CPU>(std::lround(std::clamp(mixed, 0.0F, 255.0F)));
  };
  return SkColorSetARGB(
      channel(SkColorGetA(from), SkColorGetA(to)), channel(SkColorGetR(from), SkColorGetR(to)),
      channel(SkColorGetG(from), SkColorGetG(to)), channel(SkColorGetB(from), SkColorGetB(to)));
}

}  // namespace veyrune::toolkit
