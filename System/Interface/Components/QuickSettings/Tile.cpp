// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/QuickSettings/Tile.h"

#include <cmath>
#include <string>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Components/Pressable.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
namespace {

constexpr float kPadding = 16;
constexpr float kDetailsWidth = 44;

}  // namespace

void ToggleTile::setChecked(bool checked) {
  if (checked != checked_) {
    checked_ = checked;
    invalidate();
  }
}

void ToggleTile::setSubtitle(std::string subtitle) {
  if (subtitle != subtitle_) {
    subtitle_ = std::move(subtitle);
    invalidate();
  }
}

void ToggleTile::setIcon(sk_sp<SkImage> icon) {
  if (icon != icon_) {
    icon_ = std::move(icon);
    invalidate();
  }
}

void ToggleTile::click() {
  if (details_ && touchedAt_ > size().width() - kDetailsWidth) {
    // Copied, as the callback may destroy the tile.
    const auto details = details_;
    details();
    return;
  }
  if (const auto callback = toggled_) {
    callback(!checked_);
  }
}

EventResult ToggleTile::handle(const TouchEvent& event) {
  // A release has no position of its own, so the last one is kept.
  if (event.phase == TouchPhase::Down || event.phase == TouchPhase::Motion) {
    touchedAt_ = event.position.x();
  }
  return Pressable::handle(event);
}

SkSize ToggleTile::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 180;
  return {width, appearance.metrics.tileHeight};
}

void ToggleTile::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  const ColorRole ink = checked_ ? ColorRole::OnAccent : ColorRole::TextPrimary;
  const int saved = canvas.save();
  press(canvas, *this, appearance, pressDepth());
  fillRect(canvas, bounds, metrics.radiusMedium,
           shade(*this, appearance.color(checked_ ? ColorRole::Accent : ColorRole::SurfaceRaised)));
  float left = kPadding;
  if (icon_) {
    drawImage(canvas, icon_,
              SkRect::MakeXYWH(left, (bounds.height() - metrics.iconSmall) / 2, metrics.iconSmall,
                               metrics.iconSmall));
    left += metrics.iconSmall + metrics.grid + metrics.grid / 2;
  }
  float right = bounds.width() - metrics.grid;
  if (details_) {
    drawGlyph(canvas, Glyph::Chevron,
              SkRect::MakeXYWH(bounds.width() - kDetailsWidth + metrics.grid,
                               (bounds.height() - metrics.iconSmall) / 2, metrics.iconSmall,
                               metrics.iconSmall),
              shade(*this, appearance.color(ink)));
    right = bounds.width() - kDetailsWidth;
  }
  const float middle = bounds.height() / 2;
  TextStyle title = textStyle(appearance, TextRole::Label, ink);
  title.color = shade(*this, title.color);
  titleBlock_.set(title_, title);
  if (subtitle_.empty()) {
    titleBlock_.paint(canvas, SkRect::MakeLTRB(left, 0, right, bounds.height()));
  } else {
    TextStyle subtitle = textStyle(appearance, TextRole::Caption, ink);
    subtitle.color = shade(*this, withAlpha(subtitle.color, 0.8F));
    subtitleBlock_.set(subtitle_, subtitle);
    titleBlock_.paint(canvas, SkRect::MakeLTRB(left, middle - 20, right, middle));
    subtitleBlock_.paint(canvas, SkRect::MakeLTRB(left, middle + 1, right, middle + 19));
  }
  canvas.restoreToCount(saved);
}

Semantics ToggleTile::semantics() const {
  return {.role = Role::Toggle, .label = title_, .value = subtitle_, .checked = checked_};
}

}  // namespace veyrune::toolkit
