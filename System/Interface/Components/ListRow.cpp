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
// A leading tile and the space before and after it. Vetrio's tiles leave a
// margin of their own within their box.
constexpr float kTileSize = 36;
constexpr float kTilePadding = 12;
constexpr float kTileSpace = 10;
constexpr float kChevronSize = 18;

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
  if (icon != icon_) {
    icon_ = std::move(icon);
    invalidate();
  }
}

void ListRow::setTile(sk_sp<SkImage> tile) {
  tile_ = true;
  setIcon(std::move(tile));
}

float ListRow::textInset() const {
  if (tile_) {
    return kTilePadding + kTileSize + kTileSpace;
  }
  return icon_ ? kPadding + Metrics{}.iconSmall + kPadding : kPadding;
}

void ListRow::setAction(bool action) {
  if (action != action_) {
    action_ = action;
    invalidate();
  }
}

void ListRow::setAccessory(sk_sp<SkImage> accessory) {
  if (accessory != accessory_) {
    accessory_ = std::move(accessory);
    invalidate();
  }
}

void ListRow::setTrailing(Trailing trailing) {
  if (trailing == trailing_) {
    return;
  }
  const auto isSwitch = [](Trailing each) {
    return each == Trailing::SwitchOff || each == Trailing::SwitchOn;
  };
  // A switch that turns travels; one that has just appeared is where it is.
  const bool travel = isSwitch(trailing_) && isSwitch(trailing) && host();
  trailing_ = trailing;
  const float end = trailing == Trailing::SwitchOn ? 1.0F : 0.0F;
  if (travel) {
    knob_.to(end, appearance().motion.snappy);
    animate();
  } else {
    knob_.set(end);
  }
  invalidate();
}

bool ListRow::onFrame(Time now) {
  const bool pressing = Pressable::onFrame(now);
  const bool travelling = knob_.running() && knob_.advance(now);
  invalidate();
  return pressing || travelling;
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

void ListRow::setDropTarget(bool target) {
  if (target != dropTarget_) {
    dropTarget_ = target;
    invalidate();
  }
}

void ListRow::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  if (pressDepth() > 0) {
    fillRect(canvas, bounds, metrics.radiusSmall,
             withAlpha(appearance.color(ColorRole::TextPrimary), 0.08F * pressDepth()));
  }
  if (dropTarget_) {
    const SkColor accent = appearance.color(ColorRole::Accent);
    fillRect(canvas, bounds, metrics.radiusSmall, withAlpha(accent, 0.24F));
    strokeRect(canvas, bounds.makeInset(1, 1), metrics.radiusSmall, accent, 2);
  }
  float right = bounds.width() - kPadding;
  const float middle = bounds.height() / 2;
  const auto iconAt = [&](float x) {
    return SkRect::MakeXYWH(x, middle - metrics.iconSmall / 2, metrics.iconSmall,
                            metrics.iconSmall);
  };

  const float left = textInset();
  if (tile_) {
    drawImage(canvas, icon_,
              SkRect::MakeXYWH(kTilePadding, middle - kTileSize / 2, kTileSize, kTileSize));
  } else if (icon_) {
    drawImage(canvas, icon_, iconAt(kPadding));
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
      right -= kChevronSize;
      drawGlyph(canvas, Glyph::Chevron,
                SkRect::MakeXYWH(right, middle - kChevronSize / 2, kChevronSize, kChevronSize),
                appearance.color(ColorRole::TextSecondary));
      right -= metrics.grid / 2;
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
                 knob_.value(), appearance);
      right -= metrics.grid;
      break;
  }
  TextStyle title = textStyle(appearance, TextRole::Body,
                              selected_ || action_ ? ColorRole::Accent : ColorRole::TextPrimary);
  title.format.weight = selected_ ? 600 : title.format.weight;
  titleBlock_.set(title_, title);
  if (!value_.empty()) {
    TextStyle style = textStyle(appearance, TextRole::Label, ColorRole::TextSecondary);
    style.alignment = TextAlignment::End;
    valueBlock_.set(value_, style);
    // What the title leaves, and at least two fifths of the room.
    const float room = right - left;
    const float spare = room - titleBlock_.measure(room).width() - metrics.grid;
    const float width =
        std::min(valueBlock_.measure(bounds.width()).width() + 1, std::max(spare, room * 0.4F));
    valueBlock_.paint(canvas, SkRect::MakeLTRB(right - width, 0, right, bounds.height()));
    right -= width + metrics.grid;
  }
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
