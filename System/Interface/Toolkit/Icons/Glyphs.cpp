// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Glyphs.h"

#include <algorithm>

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {

void drawGlyph(SkCanvas& canvas, Glyph glyph, const SkRect& box, SkColor color) {
  const float side = std::min(box.width(), box.height());
  const float x = box.centerX() - side / 2;
  const float y = box.centerY() - side / 2;
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(color);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(std::max(side / 11, 1.5F));
  paint.setStrokeCap(SkPaint::kRound_Cap);
  paint.setStrokeJoin(SkPaint::kRound_Join);
  // Coordinates on a grid of 24 across the side.
  const auto px = [x, side](float value) { return x + value * side / 24; };
  const auto py = [y, side](float value) { return y + value * side / 24; };
  const auto line = [&](float ax, float ay, float bx, float by) {
    canvas.drawLine(px(ax), py(ay), px(bx), py(by), paint);
  };
  switch (glyph) {
    case Glyph::Chevron:
      line(9, 6, 15, 12);
      line(15, 12, 9, 18);
      break;
    case Glyph::Check:
      line(5, 13, 10, 18);
      line(10, 18, 19, 7);
      break;
  }
}

void drawSwitch(SkCanvas& canvas, const SkRect& box, float on, const Appearance& appearance) {
  const float part = std::clamp(on, 0.0F, 1.0F);
  const float radius = box.height() / 2;
  fillRect(
      canvas, box, radius,
      mixColors(appearance.color(ColorRole::Separator), appearance.color(ColorRole::Accent), part));
  const float knob = box.height() - 8;
  const float left = box.left() + 4 + part * (box.width() - 8 - knob);
  fillRect(canvas, SkRect::MakeXYWH(left, box.top() + 4, knob, knob), knob / 2,
           mixColors(appearance.color(ColorRole::TextSecondary),
                     appearance.color(ColorRole::OnAccent), part));
}

}  // namespace veyrune::toolkit
