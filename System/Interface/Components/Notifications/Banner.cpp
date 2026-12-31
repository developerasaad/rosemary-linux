// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Notifications/Banner.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Icon.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Theme/Appearance.h"

namespace veyrune::interface {
namespace {

constexpr float kPadding = 16;
constexpr float kSpacing = 12;
// The heights of the card without and with its row of actions.
constexpr float kCard = 96;
constexpr float kCardWithActions = 152;

}  // namespace

void Banner::setNotification(const services::Notification& notification) {
  clearChildren();
  icon_ = nullptr;
  std::vector<services::NotificationAction> buttons;
  for (const services::NotificationAction& action : notification.actions) {
    if (action.key != kDefaultAction && buttons.size() < kActions) {
      buttons.push_back(action);
    }
  }
  actions_ = !buttons.empty();

  const toolkit::Metrics metrics;
  auto& swipe = emplace<toolkit::Swipeable>(toolkit::Axis::Vertical, -1);
  swipe.setOnDismiss([this] {
    if (dismissed_) {
      dismissed_();
    }
  });
  toolkit::Panel& card = swipe.setContent(std::make_unique<toolkit::Panel>(
      toolkit::ColorRole::SurfaceRaised, metrics.radiusMedium, toolkit::Insets::all(kPadding)));
  card.setOnTap([this] {
    if (opened_) {
      opened_();
    }
  });
  auto& column = card.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 4.0F);
  auto& line = column.emplace<toolkit::Linear>(toolkit::Axis::Horizontal, kSpacing);
  line.setFlex(1);
  icon_ = &line.emplace<toolkit::Icon>(kIconSize);
  icon_->setAlign(toolkit::Align::Center, toolkit::Align::Center);
  auto& words = line.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 2.0F);
  words.setFlex(1);
  words.setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  const std::string& title =
      notification.summary.empty() ? notification.appName : notification.summary;
  words.emplace<toolkit::Label>(title, toolkit::TextRole::Headline);
  if (!notification.body.empty()) {
    toolkit::Label& body = words.emplace<toolkit::Label>(
        notification.body, toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary);
    body.setMaxLines(2);
  }
  if (actions_) {
    auto& row = column.emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 8.0F);
    for (const services::NotificationAction& action : buttons) {
      toolkit::Button& button =
          row.emplace<toolkit::Button>(action.label, toolkit::ButtonStyle::Plain);
      button.setFlex(1);
      button.setOnClick([this, key = action.key] {
        if (action_) {
          action_(key);
        }
      });
    }
  }
}

void Banner::setIcon(sk_sp<SkImage> icon) {
  if (icon_) {
    icon_->setImage(std::move(icon));
  }
}

float Banner::height() const { return (actions_ ? kCardWithActions : kCard) + 2 * kMargin; }

void Banner::layoutChildren(const toolkit::Appearance& appearance) {
  const SkRect inside = toolkit::Insets::all(kMargin).inside(size());
  for (const auto& child : children()) {
    child->arrange(inside, appearance);
  }
}

}  // namespace veyrune::interface
