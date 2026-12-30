// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/StatusBar.h"

#include <algorithm>
#include <utility>

#include "Interface/Components/Controls.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::screens {
namespace {

constexpr float kIcon = 18;

}  // namespace

StatusBar::StatusBar(Context& context) : context_(context) {
  close_ = &emplace<ui::GlyphButton>(ui::Glyph::Close, "Close");
  close_->setOnClick([this] {
    if (closed_) {
      closed_();
    }
  });
  close_->setVisible(false);
  keyboardButton_ = &emplace<ui::GlyphButton>(ui::Glyph::Keyboard, "Keyboard");
  keyboardButton_->setOnClick([this] {
    if (keyboard_) {
      keyboard_();
    }
  });
  keyboardButton_->setVisible(false);
  const auto changed = [this] { refresh(); };
  subscriptions_ = {
      context_.network.changed().connect(changed), context_.bluetooth.changed().connect(changed),
      context_.audio.changed().connect(changed), context_.power.changed().connect(changed)};
}

void StatusBar::setTime(std::string time) {
  if (time != time_) {
    time_ = std::move(time);
    invalidate();
  }
}

void StatusBar::setForeground(std::string title, bool keyboardControl) {
  if (title == title_ && keyboardControl == keyboardButton_->visible()) {
    return;
  }
  title_ = std::move(title);
  close_->setVisible(!title_.empty());
  keyboardButton_->setVisible(keyboardControl);
  invalidate();
  requestLayout();
}

void StatusBar::setSolid(bool solid) {
  if (solid != solid_) {
    solid_ = solid;
    invalidate();
  }
}

void StatusBar::refresh() {
  const auto& appearance = this->appearance();
  const SkColor color = appearance.color(ui::ColorRole::TextPrimary);
  std::array<std::optional<Indicator>, 4> next;
  next[0] = wifiIndicator(context_.network.state());
  next[1] = bluetoothIndicator(context_.bluetooth.state());
  if (const auto& volume = context_.audio.state(); volume && volume->muted) {
    next[2] = Indicator{.symbol = "status/volume", .state = volumeState(volume), .label = "Muted"};
  }
  next[3] = batteryIndicator(context_.power.state());
  battery_ = next[3] ? next[3]->text : std::string();
  for (std::size_t i = 0; i < next.size(); ++i) {
    present_[i] = next[i].has_value() && next[i]->available;
    if (!present_[i]) {
      indicators_[i].label.clear();
      continue;
    }
    indicators_[i].label = next[i]->label;
    context_.images.symbol(indicators_[i].slot, next[i]->symbol, next[i]->state, kIcon, color,
                           [this, i](sk_sp<SkImage> image) {
                             indicators_[i].image = std::move(image);
                             invalidate();
                           });
  }
  invalidate();
}

void StatusBar::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  if (solid_) {
    SkPaint paint;
    paint.setColor(appearance.color(ui::ColorRole::Background));
    canvas.drawRect(localBounds(), paint);
  }
  const float height = size().height();
  const ui::TextStyle small =
      ui::textStyle(appearance, ui::TextRole::Label, ui::ColorRole::TextPrimary);
  float right = size().width() - 16;
  if (present_[3] && !battery_.empty()) {
    batteryBlock_.set(battery_, small);
    const float width = batteryBlock_.measure(100).width();
    batteryBlock_.paint(canvas, SkRect::MakeXYWH(right - width, 0, width + 1, height));
    right -= width + 4;
  }
  for (std::size_t i = indicators_.size(); i-- > 0;) {
    if (present_[i] && indicators_[i].image) {
      right -= kIcon;
      ui::drawImage(canvas, indicators_[i].image,
                    SkRect::MakeXYWH(right, (height - kIcon) / 2, kIcon, kIcon));
      right -= 6;
    }
  }
  if (keyboardButton_->visible()) {
    right -= ui::GlyphButton::kSide;
  }
  timeBlock_.set(time_, small);
  const float timeWidth = timeBlock_.measure(100).width();
  if (title_.empty()) {
    timeBlock_.paint(canvas, SkRect::MakeXYWH(20, 0, timeWidth + 1, height));
    return;
  }
  const float left = ui::GlyphButton::kSide + 8;
  titleBlock_.set(title_,
                  ui::textStyle(appearance, ui::TextRole::Headline, ui::ColorRole::TextPrimary));
  titleBlock_.paint(canvas,
                    SkRect::MakeLTRB(left, 0, std::max(left, right - timeWidth - 12), height));
  timeBlock_.paint(canvas, SkRect::MakeXYWH(right - timeWidth - 4, 0, timeWidth + 1, height));
}

ui::EventResult StatusBar::handle(const ui::TouchEvent& event) {
  const bool tap = tap_.handle(event);
  if (tap && opened_) {
    const auto opened = opened_;
    opened();
  }
  return ui::EventResult::Handled;
}

ui::Semantics StatusBar::semantics() const {
  std::string label = time_;
  for (const Shown& indicator : indicators_) {
    if (!indicator.label.empty()) {
      label += ", " + indicator.label;
    }
  }
  return {.role = ui::Role::Button, .label = label};
}

void StatusBar::layoutChildren(const ui::Appearance& appearance) {
  close_->arrange(SkRect::MakeXYWH(4, (size().height() - ui::GlyphButton::kSide) / 2,
                                   ui::GlyphButton::kSide, ui::GlyphButton::kSide),
                  appearance);
  // Left of the indicators, which take at most this much of the end.
  keyboardButton_->arrange(
      SkRect::MakeXYWH(size().width() - 150, (size().height() - ui::GlyphButton::kSide) / 2,
                       ui::GlyphButton::kSide, ui::GlyphButton::kSide),
      appearance);
}

}  // namespace veyrune::screens
