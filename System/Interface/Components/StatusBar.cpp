// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/StatusBar.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Icon.h"
#include "Interface/Components/Indicators.h"
#include "Interface/Components/Label.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::interface {
namespace {

constexpr float kIcon = 18;
// The margin at each end of the bar, and between content and an opening.
constexpr float kEdge = 16;
constexpr float kGap = 8;
constexpr float kDot = 3;

}  // namespace

StatusBar::StatusBar(Context& context) : context_(context) {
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

void StatusBar::setNotifications(bool pending) {
  if (pending != notifications_) {
    notifications_ = pending;
    invalidate();
  }
}

void StatusBar::setOpening(SkIRect opening) {
  if (opening != opening_) {
    opening_ = opening;
    invalidate();
  }
}

void StatusBar::setTone(toolkit::BarTone tone) {
  if (tone != tone_) {
    tone_ = tone;
    // The icons are tinted.
    refresh();
  }
}

void StatusBar::refresh() {
  const auto& appearance = this->appearance();
  const SkColor color = appearance.barForeground(tone_);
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

void StatusBar::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  const float height = size().height();
  const float width = size().width();
  toolkit::TextStyle small =
      toolkit::textStyle(appearance, toolkit::TextRole::Label, toolkit::ColorRole::TextPrimary);
  small.color = appearance.barForeground(tone_);
  // The content lies in the parts of the bar on either side of an opening.
  const float leftLimit =
      opening_.isEmpty() ? width - kEdge : static_cast<float>(opening_.left()) - kGap;
  const float rightLimit = opening_.isEmpty() ? kEdge : static_cast<float>(opening_.right()) + kGap;

  timeBlock_.set(time_, small);
  const float timeWidth = timeBlock_.measure(100).width();
  timeBlock_.paint(canvas, SkRect::MakeXYWH(kEdge, 0, timeWidth + 1, height));
  float cursor = kEdge + timeWidth + kGap;
  if (notifications_ && cursor + 2 * kDot <= leftLimit) {
    SkPaint dot;
    dot.setAntiAlias(true);
    dot.setColor(appearance.color(toolkit::ColorRole::Accent));
    canvas.drawCircle(cursor + kDot, height / 2, kDot, dot);
  }

  // The right side is laid out from its end inwards.
  cursor = width - kEdge;
  if (present_[3] && !battery_.empty()) {
    batteryBlock_.set(battery_, small);
    const float batteryWidth = batteryBlock_.measure(100).width();
    if (cursor - batteryWidth >= rightLimit) {
      batteryBlock_.paint(canvas,
                          SkRect::MakeXYWH(cursor - batteryWidth, 0, batteryWidth + 1, height));
      cursor -= batteryWidth + 4;
    }
  }
  for (std::size_t i = indicators_.size(); i-- > 0;) {
    if (!present_[i] || !indicators_[i].image || cursor - kIcon < rightLimit) {
      continue;
    }
    cursor -= kIcon;
    toolkit::drawImage(canvas, indicators_[i].image,
                       SkRect::MakeXYWH(cursor, (height - kIcon) / 2, kIcon, kIcon));
    cursor -= 6;
  }
}

toolkit::EventResult StatusBar::handle(const toolkit::TouchEvent& event) {
  // One that nothing is pulled from, as in the shade, leaves touches to what holds it.
  if (!pull_.begin) {
    return toolkit::EventResult::Ignored;
  }
  using State = toolkit::DragRecognizer::State;
  if (event.phase == toolkit::TouchPhase::Down) {
    pressedAt_ = event.position.x();
  }
  const State before = drag_.state();
  const State state = drag_.handle(event);
  if (state == State::Dragging) {
    if (before != State::Dragging && pull_.begin) {
      const float middle = opening_.isEmpty()
                               ? size().width() / 2
                               : static_cast<float>(opening_.left() + opening_.right()) / 2;
      pull_.begin(pressedAt_ < middle);
    }
    if (pull_.move) {
      pull_.move(drag_.translation());
    }
    return toolkit::EventResult::Captured;
  }
  if (before == State::Dragging && pull_.end) {
    pull_.end(state == State::Finished ? drag_.velocity() : 0);
  }
  return toolkit::EventResult::Handled;
}

toolkit::Semantics StatusBar::semantics() const {
  std::string label = time_;
  for (const Shown& indicator : indicators_) {
    if (!indicator.label.empty()) {
      label += ", " + indicator.label;
    }
  }
  return {.role = toolkit::Role::Button, .label = label};
}

}  // namespace veyrune::interface
