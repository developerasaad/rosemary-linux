// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Glyphs.h"

#include <algorithm>

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"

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
  const auto rect = [&](float l, float t, float r, float b, float radius) {
    canvas.drawRoundRect(SkRect::MakeLTRB(px(l), py(t), px(r), py(b)), radius * side / 24,
                         radius * side / 24, paint);
  };
  switch (glyph) {
    case Glyph::Close:
      line(6, 6, 18, 18);
      line(18, 6, 6, 18);
      break;
    case Glyph::Back:
      line(15, 5, 8, 12);
      line(8, 12, 15, 19);
      break;
    case Glyph::Chevron:
      line(9, 6, 15, 12);
      line(15, 12, 9, 18);
      break;
    case Glyph::Check:
      line(5, 13, 10, 18);
      line(10, 18, 19, 7);
      break;
    case Glyph::Lock:
      rect(5, 11, 19, 21, 3);
      line(8, 11, 8, 8);
      canvas.drawArc(SkRect::MakeLTRB(px(8), py(3), px(16), py(12)), 180, 180, false, paint);
      line(16, 8, 16, 11);
      break;
    case Glyph::Keyboard:
      rect(2, 6, 22, 18, 3);
      line(6, 10, 6.2F, 10);
      line(10, 10, 10.2F, 10);
      line(14, 10, 14.2F, 10);
      line(18, 10, 18.2F, 10);
      line(8, 14, 16, 14);
      break;
    case Glyph::Plus:
      line(12, 5, 12, 19);
      line(5, 12, 19, 12);
      break;
    case Glyph::Refresh:
      canvas.drawArc(SkRect::MakeLTRB(px(5), py(5), px(19), py(19)), -30, 300, false, paint);
      line(18, 4, 18, 9);
      line(18, 9, 13, 9);
      break;
    case Glyph::Power:
      canvas.drawArc(SkRect::MakeLTRB(px(4), py(4), px(20), py(20)), -55, 290, false, paint);
      line(12, 2, 12, 11);
      break;
    case Glyph::Settings:
      // A wheel with eight teeth.
      canvas.drawCircle(px(12), py(12), 3 * side / 24, paint);
      canvas.drawCircle(px(12), py(12), 7 * side / 24, paint);
      for (int tooth = 0; tooth < 8; ++tooth) {
        canvas.save();
        canvas.rotate(static_cast<float>(tooth) * 45, px(12), py(12));
        line(12, 2.5F, 12, 5);
        canvas.restore();
      }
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
