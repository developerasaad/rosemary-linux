// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/ListRow.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/Label.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
namespace {

constexpr float kPadding = 16;

}  // namespace

void ListRow::setTitle(std::string title) {
  if (title != title_) {
    title_ = std::move(title);
    invalidate();
  }
}

void ListRow::setSubtitle(std::string subtitle) {
  if (subtitle != subtitle_) {
    subtitle_ = std::move(subtitle);
    invalidate();
  }
}

void ListRow::setIcon(sk_sp<SkImage> icon) {
  icon_ = std::move(icon);
  invalidate();
}

void ListRow::setAccessory(sk_sp<SkImage> accessory) {
  accessory_ = std::move(accessory);
  invalidate();
}

void ListRow::setTrailing(Trailing trailing) {
  if (trailing != trailing_) {
    trailing_ = trailing;
    invalidate();
  }
}

void ListRow::setValue(std::string value) {
  if (value != value_) {
    value_ = std::move(value);
    invalidate();
  }
}

void ListRow::setSelected(bool selected) {
  if (selected != selected_) {
    selected_ = selected;
    invalidate();
  }
}

SkSize ListRow::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
  return {width, appearance.metrics.rowHeight};
}

void ListRow::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  if (pressDepth() > 0) {
    fillRect(canvas, bounds, metrics.radiusSmall,
             withAlpha(appearance.color(ColorRole::TextPrimary), 0.08F * pressDepth()));
  }
  float left = kPadding;
  float right = bounds.width() - kPadding;
  const float middle = bounds.height() / 2;
  const auto iconAt = [&](float x) {
    return SkRect::MakeXYWH(x, middle - metrics.iconSmall / 2, metrics.iconSmall,
                            metrics.iconSmall);
  };
  if (icon_) {
    drawImage(canvas, icon_, iconAt(left));
    left += metrics.iconSmall + kPadding;
  }
  if (accessory_) {
    right -= metrics.iconSmall;
    drawImage(canvas, accessory_, iconAt(right));
    right -= metrics.grid;
  }
  switch (trailing_) {
    case Trailing::None:
      break;
    case Trailing::Chevron:
      right -= metrics.iconSmall;
      drawGlyph(canvas, Glyph::Chevron, iconAt(right), appearance.color(ColorRole::TextSecondary));
      right -= metrics.grid;
      break;
    case Trailing::Check:
      right -= metrics.iconSmall;
      drawGlyph(canvas, Glyph::Check, iconAt(right), appearance.color(ColorRole::Accent));
      right -= metrics.grid;
      break;
    case Trailing::SwitchOff:
    case Trailing::SwitchOn:
      right -= kSwitchWidth;
      drawSwitch(canvas,
                 SkRect::MakeXYWH(right, middle - kSwitchHeight / 2, kSwitchWidth, kSwitchHeight),
                 trailing_ == Trailing::SwitchOn, appearance);
      right -= metrics.grid;
      break;
  }
  if (!value_.empty()) {
    TextStyle style = textStyle(appearance, TextRole::Label, ColorRole::TextSecondary);
    style.alignment = TextAlignment::End;
    valueBlock_.set(value_, style);
    const float width =
        std::min(valueBlock_.measure(bounds.width()).width() + 1, (right - left) * 0.6F);
    valueBlock_.paint(canvas, SkRect::MakeLTRB(right - width, 0, right, bounds.height()));
    right -= width + metrics.grid;
  }
  TextStyle title =
      textStyle(appearance, TextRole::Body, selected_ ? ColorRole::Accent : ColorRole::TextPrimary);
  title.format.weight = selected_ ? 600 : title.format.weight;
  titleBlock_.set(title_, title);
  if (subtitle_.empty()) {
    titleBlock_.paint(canvas, SkRect::MakeLTRB(left, 0, right, bounds.height()));
    return;
  }
  subtitleBlock_.set(subtitle_, textStyle(appearance, TextRole::Caption, ColorRole::TextSecondary));
  titleBlock_.paint(canvas, SkRect::MakeLTRB(left, middle - 21, right, middle + 1));
  subtitleBlock_.paint(canvas, SkRect::MakeLTRB(left, middle + 3, right, middle + 21));
}

Semantics ListRow::semantics() const {
  return {.role = Role::ListItem,
          .label = title_,
          .value = subtitle_.empty() ? value_ : subtitle_,
          .checked = trailing_ == Trailing::SwitchOn    ? std::optional<bool>(true)
                     : trailing_ == Trailing::SwitchOff ? std::optional<bool>(false)
                     : selected_                        ? std::optional<bool>(true)
                                                        : std::nullopt};
}

List::List() : rows_(&setContent(std::make_unique<Linear>(Axis::Vertical))) {}

}  // namespace veyrune::toolkit
