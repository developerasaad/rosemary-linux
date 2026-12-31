// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Button.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
void Button::setTitle(std::string title) {
  if (title != title_) {
    title_ = std::move(title);
    invalidate();
    requestLayout();
  }
}

void Button::setIcon(sk_sp<SkImage> icon) {
  icon_ = std::move(icon);
  invalidate();
  requestLayout();
}

void Button::setIconShown(bool shown) {
  if (shown != iconShown_) {
    iconShown_ = shown;
    invalidate();
  }
}

SkRect Button::iconArea(const Appearance& appearance) const {
  const float side = appearance.metrics.iconApplication;
  return SkRect::MakeXYWH(std::round((size().width() - side) / 2), appearance.metrics.grid, side,
                          side);
}

TextStyle Button::titleStyle(const Appearance& appearance) const {
  const ColorRole color = style_ == ButtonStyle::Filled  ? ColorRole::OnAccent
                          : style_ == ButtonStyle::Plain ? ColorRole::Accent
                                                         : ColorRole::TextPrimary;
  TextStyle style = textStyle(
      appearance, style_ == ButtonStyle::Tile ? TextRole::Caption : TextRole::Headline, color);
  style.alignment = TextAlignment::Center;
  return style;
}

SkSize Button::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const Metrics& metrics = appearance.metrics;
  block_.set(title_, titleStyle(appearance));
  const SkSize text = block_.measure(constraints.maxWidth);
  if (style_ == ButtonStyle::Tile) {
    return {metrics.iconApplication + 2 * metrics.grid + metrics.grid / 2,
            metrics.iconApplication + metrics.grid + text.height() + 2 * metrics.grid};
  }
  float width = text.width() + 2 * 3 * metrics.grid;
  if (icon_) {
    width += metrics.iconSmall + (title_.empty() ? 0 : metrics.grid);
    if (title_.empty()) {
      width = metrics.controlHeight;
    }
  }
  return {std::max(width, metrics.minTouch), metrics.controlHeight};
}

void Button::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  block_.set(title_, titleStyle(appearance));
  const int saved = canvas.save();
  press(canvas, *this, appearance, pressDepth());
  if (style_ == ButtonStyle::Tile) {
    const SkRect icon = iconArea(appearance);
    if (iconShown_) {
      drawImage(canvas, icon_, icon);
    }
    block_.paint(canvas, SkRect::MakeLTRB(0, icon.bottom() + metrics.grid, bounds.width(),
                                          bounds.height() - metrics.grid / 2));
  } else {
    const float radius = bounds.height() / 2;
    if (style_ == ButtonStyle::Filled) {
      fillRect(canvas, bounds, radius, shade(*this, appearance.color(ColorRole::Accent)));
    } else if (style_ == ButtonStyle::Tonal) {
      fillRect(canvas, bounds, radius, shade(*this, appearance.color(ColorRole::SurfaceRaised)));
    }
    if (pressDepth() > 0) {
      fillRect(canvas, bounds, radius,
               withAlpha(appearance.color(ColorRole::TextPrimary), 0.08F * pressDepth()));
    }
    SkRect text = bounds.makeInset(metrics.grid, 0);
    if (icon_) {
      const float side = metrics.iconSmall;
      const float wide = title_.empty() ? 0 : block_.measure(bounds.width()).width();
      const float total = side + (title_.empty() ? 0 : metrics.grid + wide);
      const float left = (bounds.width() - total) / 2;
      drawImage(canvas, icon_, SkRect::MakeXYWH(left, (bounds.height() - side) / 2, side, side));
      text = SkRect::MakeXYWH(left + side + metrics.grid, 0, wide, bounds.height());
    }
    block_.paint(canvas, text);
  }
  canvas.restoreToCount(saved);
}

Semantics Button::semantics() const {
  return {.role = Role::Button, .label = name_.empty() ? title_ : name_};
}

void GlyphButton::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (pressDepth() > 0) {
    fillRect(canvas, localBounds(), size().height() / 2,
             withAlpha(appearance.color(ColorRole::TextPrimary), 0.12F * pressDepth()));
  }
  drawGlyph(canvas, glyph_, localBounds().makeInset(11, 11),
            appearance.color(ColorRole::TextPrimary));
}

}  // namespace veyrune::toolkit
