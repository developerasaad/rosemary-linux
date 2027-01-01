// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Notifications/NotificationPanel.h"

#include <memory>
#include <utility>

#include "Interface/Components/Panel.h"

namespace veyrune::interface {

NotificationPanel::NotificationPanel(Context& context) {
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  auto& header = column_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 4.0F,
                                                   toolkit::Insets{8, 0, 0, 0});
  date_ = &header.emplace<toolkit::Label>("", toolkit::TextRole::Headline);
  date_->setFlex(1);
  date_->setPreferredSize({0, 44});
  date_->setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  scroll_ = &column_->emplace<toolkit::ScrollView>();
  scroll_->setFlex(1);
  auto& content =
      scroll_->setContent(std::make_unique<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F));
  list_ = &content.emplace<NotificationList>(context);
  lines_ = &content.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  lines_->setVisible(false);
}

void NotificationPanel::setLocked(bool locked) {
  list_->setVisible(!locked);
  lines_->setVisible(locked);
}

void NotificationPanel::setLockedLines(const std::vector<std::string>& lines) {
  lines_->clearChildren();
  for (const std::string& line : lines) {
    auto& card = lines_->emplace<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                                 toolkit::Insets::symmetric(16, 12));
    card.emplace<toolkit::Label>(line, toolkit::TextRole::Label);
  }
  if (lines.empty()) {
    auto& empty = lines_->emplace<toolkit::Label>("No notifications", toolkit::TextRole::Label,
                                                  toolkit::ColorRole::TextSecondary);
    empty.setAlignment(toolkit::TextAlignment::Center);
    empty.setPreferredSize({0, 40});
  }
}

float NotificationPanel::dragLimit() const {
  // A list that does not scroll leaves all of the panel to the shade.
  return scroll_->maxScrollOffset() > 0 ? scroll_->bounds().top() : size().height();
}

bool NotificationPanel::listAtEnd() const {
  return scroll_->scrollOffset() >= scroll_->maxScrollOffset() - 0.5F;
}

void NotificationPanel::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
}

}  // namespace veyrune::interface
