// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Bars.h"

#include <algorithm>
#include <memory>

#include "Interface/Layouts.h"
#include "Interface/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::shell {
namespace {

constexpr float kSpacing = 6;
constexpr float kMargin = 20;
constexpr float kPillWidth = 120;
constexpr float kPillHeight = 5;
// The opacity of an indicator whose service does not answer.
constexpr float kUnavailable = 0.4F;

}  // namespace

StatusBar::StatusBar() {
  auto& row = emplace<ui::Linear>(ui::Axis::Horizontal, kSpacing,
                                  ui::Insets::symmetric(kMargin, 0));
  clock_ = &row.emplace<ui::Label>("", ui::TextRole::Label);
  row.emplace<ui::View>().setFlex(1);
  for (ui::Icon*& icon : icons_) {
    icon = &row.emplace<ui::Icon>(kIconSize);
    icon->setVisible(false);
  }
  charge_ = &row.emplace<ui::Label>("", ui::TextRole::Caption);
  charge_->setVisible(false);
}

void StatusBar::setTime(std::string time) { clock_->setText(std::move(time)); }

void StatusBar::setIndicator(Slot slot, const std::optional<Indicator>& indicator) {
  ui::Icon& icon = *icons_.at(slot);
  icon.setVisible(indicator.has_value());
  if (indicator) {
    icon.setLabel(indicator->label);
    icon.setOpacity(indicator->available ? 1 : kUnavailable);
  }
  if (slot == kBattery) {
    charge_->setVisible(indicator && !indicator->text.empty());
    charge_->setText(indicator ? indicator->text : std::string());
  }
}

void StatusBar::setImage(Slot slot, sk_sp<SkImage> image) {
  icons_.at(slot)->setImage(std::move(image));
}

void StatusBar::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  ui::fillRect(canvas, localBounds(), 0, appearance.color(ui::ColorRole::Background));
}

ui::EventResult StatusBar::handle(const ui::TouchEvent& event) {
  if (event.phase == ui::TouchPhase::Down && !pulling_) {
    drag_.reset();
  }
  const ui::DragRecognizer::State state = drag_.handle(event);
  if (event.phase == ui::TouchPhase::Motion && state == ui::DragRecognizer::State::Dragging) {
    pulling_ = true;
    if (pulled_) {
      pulled_(std::max(event.position.y() - size().height(), 0.0F));
    }
    return ui::EventResult::Captured;
  }
  const bool over =
      event.phase == ui::TouchPhase::Up || event.phase == ui::TouchPhase::Cancel;
  if (over && pulling_) {
    pulling_ = false;
    const float velocity =
        state == ui::DragRecognizer::State::Finished ? drag_.velocity() : 0.0F;
    drag_.reset();
    if (released_) {
      released_(velocity);
    }
  }
  return ui::EventResult::Handled;
}

void GestureBar::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  ui::fillRect(canvas, localBounds(), 0, appearance.color(ui::ColorRole::Background));
  const SkRect pill = SkRect::MakeXYWH((size().width() - kPillWidth) / 2,
                                       (size().height() - kPillHeight) / 2, kPillWidth,
                                       kPillHeight);
  ui::fillRect(canvas, pill, kPillHeight / 2,
               ui::withAlpha(appearance.color(ui::ColorRole::TextPrimary), 0.6F));
}

void GestureBar::report(ui::EdgeSwipe swipe) {
  if (swipe == ui::EdgeSwipe::Home && home_) {
    home_();
  } else if (swipe == ui::EdgeSwipe::Switcher && switcher_) {
    switcher_();
  }
}

ui::EventResult GestureBar::handle(const ui::TouchEvent& event) {
  const ui::EdgeSwipe swipe = swipe_.handle(event);
  holdTimer_.reset();
  // A finger that has stopped sends nothing more, so a timer decides.
  if (const auto deadline = swipe_.deadline()) {
    holdTimer_ = after(*deadline - event.time,
                       [this, due = *deadline] { report(swipe_.advance(due)); });
  }
  report(swipe);
  return ui::EventResult::Captured;
}

}  // namespace veyrune::shell
