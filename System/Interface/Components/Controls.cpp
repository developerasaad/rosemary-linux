// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Controls.h"

#include <algorithm>
#include <cmath>

#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::ui {
namespace {

// The opacity of an unavailable control.
constexpr float kDisabled = 0.4F;
constexpr float kPadding = 16;
constexpr float kDetailsWidth = 44;

SkColor shade(const View& view, SkColor color) {
  return view.enabled() ? color : withAlpha(color, kDisabled);
}

// Scales the canvas about the middle of the view, for a pressed control.
void press(SkCanvas& canvas, const View& view, const Appearance& appearance, float depth) {
  const float scale = 1 - (1 - appearance.motion.pressedScale) * depth;
  const float x = view.size().width() / 2;
  const float y = view.size().height() / 2;
  canvas.translate(x, y);
  canvas.scale(scale, scale);
  canvas.translate(-x, -y);
}

}  // namespace

void drawImage(SkCanvas& canvas, const sk_sp<SkImage>& image, const SkRect& box) {
  if (!image || box.isEmpty()) {
    return;
  }
  const auto width = static_cast<float>(image->width());
  const auto height = static_cast<float>(image->height());
  const float scale = std::min(box.width() / width, box.height() / height);
  const SkRect fitted =
      SkRect::MakeXYWH(box.centerX() - width * scale / 2, box.centerY() - height * scale / 2,
                       width * scale, height * scale);
  canvas.drawImageRect(image, fitted,
                       SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone));
}

void Label::setText(std::string text) {
  if (text != text_) {
    text_ = std::move(text);
    invalidate();
    requestLayout();
  }
}

void Label::setColor(ColorRole color) {
  if (color != color_) {
    color_ = color;
    invalidate();
  }
}

void Label::setAlignment(TextAlignment alignment) {
  alignment_ = alignment;
  invalidate();
}

void Label::setMaxLines(int lines) {
  maxLines_ = lines;
  invalidate();
  requestLayout();
}

const TextBlock& Label::shaped(const Appearance& appearance) const {
  TextStyle style = textStyle(appearance, role_, color_);
  style.alignment = alignment_;
  style.maxLines = maxLines_;
  block_.set(text_, style);
  return block_;
}

SkSize Label::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  return shaped(appearance).measure(constraints.maxWidth);
}

void Label::paint(SkCanvas& canvas, const Appearance& appearance) const {
  shaped(appearance).paint(canvas, localBounds());
}

void Icon::setImage(sk_sp<SkImage> image) {
  if (image != image_) {
    image_ = std::move(image);
    invalidate();
  }
}

void Icon::paint(SkCanvas& canvas, const Appearance&) const {
  const float side = std::min({side_, size().width(), size().height()});
  drawImage(
      canvas, image_,
      SkRect::MakeXYWH((size().width() - side) / 2, (size().height() - side) / 2, side, side));
}

Semantics Icon::semantics() const {
  return {.role = label_.empty() ? Role::None : Role::Image, .label = label_};
}

void Panel::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (background_) {
    fillRect(canvas, localBounds(), radius_, appearance.color(*background_));
  }
}

EventResult Panel::handle(const TouchEvent& event) {
  if (!background_ && !tapped_) {
    return EventResult::Ignored;
  }
  const bool tap = tap_.handle(event);
  if (tap && localBounds().contains(event.position.x(), event.position.y())) {
    if (const auto callback = tapped_) {
      callback();
    }
  }
  return EventResult::Handled;
}

void Pressable::setPressed(bool pressed) {
  if (pressed == pressed_) {
    return;
  }
  pressed_ = pressed;
  press_.to(pressed ? 1.0F : 0.0F, appearance().motion.snappy);
  invalidate();
  animate();
}

bool Pressable::onFrame(Time now) {
  const bool more = press_.advance(now);
  invalidate();
  return more;
}

void Pressable::click() {
  if (const auto callback = clicked_) {
    callback();
  }
}

EventResult Pressable::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (event.phase == TouchPhase::Down) {
    setPressed(true);
  } else if (event.phase != TouchPhase::Motion || !tap_.pressed()) {
    setPressed(false);
  }
  if (tap && enabled() && localBounds().contains(event.position.x(), event.position.y())) {
    // Last, because the callback may destroy the view.
    click();
  }
  return EventResult::Handled;
}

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
    const float side = metrics.iconApplication;
    const SkRect icon = SkRect::MakeXYWH((bounds.width() - side) / 2, metrics.grid, side, side);
    drawImage(canvas, icon_, icon);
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
  icon_ = std::move(icon);
  invalidate();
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

void Slider::setValue(float value) {
  const float clamped = std::clamp(value, 0.0F, 1.0F);
  if (drag_.state() != DragRecognizer::State::Dragging && clamped != value_) {
    value_ = clamped;
    invalidate();
  }
}

void Slider::setIcon(sk_sp<SkImage> icon) {
  icon_ = std::move(icon);
  invalidate();
}

void Slider::change(float x) {
  const float value = std::clamp(x / std::max(size().width(), 1.0F), 0.0F, 1.0F);
  if (value == value_ || !enabled()) {
    return;
  }
  value_ = value;
  invalidate();
  if (const auto callback = changed_) {
    callback(value);
  }
}

EventResult Slider::handle(const TouchEvent& event) {
  const bool tap = tap_.handle(event);
  const DragRecognizer::State state = drag_.handle(event);
  if (event.phase == TouchPhase::Motion && state == DragRecognizer::State::Dragging) {
    change(event.position.x());
    return EventResult::Captured;
  }
  if (event.phase == TouchPhase::Up && (tap || state == DragRecognizer::State::Finished)) {
    change(event.position.x());
  }
  if (event.phase == TouchPhase::Up || event.phase == TouchPhase::Cancel) {
    if (const auto callback = released_) {
      callback();
    }
  }
  return EventResult::Handled;
}

SkSize Slider::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 240;
  return {width, appearance.metrics.controlHeight};
}

void Slider::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const Metrics& metrics = appearance.metrics;
  const SkRect bounds = localBounds();
  const float radius = metrics.radiusMedium;
  fillRect(canvas, bounds, radius, appearance.color(ColorRole::SurfaceRaised));
  const int saved = canvas.save();
  canvas.clipPath(continuousRect(bounds, radius), true);
  SkPaint paint;
  paint.setColor(shade(*this, appearance.color(ColorRole::Accent)));
  paint.setAntiAlias(true);
  canvas.drawRect(SkRect::MakeWH(bounds.width() * value_, bounds.height()), paint);
  canvas.restoreToCount(saved);
  drawImage(canvas, icon_,
            SkRect::MakeXYWH(kPadding, (bounds.height() - metrics.iconSmall) / 2, metrics.iconSmall,
                             metrics.iconSmall));
}

Semantics Slider::semantics() const {
  const long percent = std::lround(value_ * 100);
  return {.role = Role::Slider, .label = label_, .value = std::to_string(percent) + " %"};
}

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

void ScreenIndicator::setScreens(int current, int count) {
  if (current != current_ || count != count_) {
    const bool resized = count != count_;
    current_ = current;
    count_ = count;
    invalidate();
    if (resized) {
      requestLayout();
    }
  }
}

SkSize ScreenIndicator::onMeasure(const Constraints&, const Appearance& appearance) {
  const float grid = appearance.metrics.grid;
  return {static_cast<float>(std::max(count_, 0)) * 2 * grid + grid, 2 * grid};
}

void ScreenIndicator::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (count_ < 2) {
    return;
  }
  const float grid = appearance.metrics.grid;
  const float middle = size().height() / 2;
  // The current screen is a short bar, the others dots.
  float x = (size().width() - static_cast<float>(count_) * 2 * grid) / 2;
  for (int i = 0; i < count_; ++i) {
    const bool here = i == current_;
    const float width = here ? 2 * grid : grid;
    const float left = here ? x : x + grid / 2;
    fillRect(canvas, SkRect::MakeXYWH(left, middle - grid / 2, width - 2, grid - 2), grid,
             appearance.color(here ? ColorRole::Accent : ColorRole::Separator));
    x += 2 * grid;
  }
}

Semantics ScreenIndicator::semantics() const {
  if (count_ < 2) {
    return {};
  }
  return {.role = Role::Text,
          .label = "Screen " + std::to_string(current_ + 1) + " of " + std::to_string(count_)};
}

}  // namespace veyrune::ui
