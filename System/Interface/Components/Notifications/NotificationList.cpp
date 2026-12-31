// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Notifications/NotificationList.h"

#include <algorithm>
#include <string>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Typography/Text.h"

namespace veyrune::screens {

NotificationList::NotificationList(Context& context)
    : ui::Linear(ui::Axis::Vertical, 8.0F), context_(context) {
  subscription_ = context_.notifications.changed().connect([this] { refresh(); });
  refresh();
}

void NotificationList::refresh() {
  clearChildren();
  const auto& list = context_.notifications.list();
  if (!list || list->empty()) {
    auto& empty =
        emplace<ui::Label>("No notifications", ui::TextRole::Label, ui::ColorRole::TextSecondary);
    empty.setAlignment(ui::TextAlignment::Center);
    empty.setPreferredSize({0, 40});
    return;
  }
  for (const services::Notification& notification : *list) {
    auto& card = emplace<ui::Panel>(ui::ColorRole::SurfaceRaised, 20.0F, ui::Insets{4, 4, 4, 4});
    auto& line = card.emplace<ui::Linear>(ui::Axis::Horizontal);
    auto& row = line.emplace<ui::ListRow>(notification.summary.empty() ? notification.appName
                                                                       : notification.summary);
    row.setFlex(1);
    row.setSubtitle(notification.body.empty() ? notification.appName : notification.body);
    row.setOnClick([this, id = notification.id, actions = notification.actions] {
      const bool open = std::any_of(actions.begin(), actions.end(), [](const auto& action) {
        return action.key == kDefaultAction;
      });
      if (open) {
        context_.notifications.invoke(id, kDefaultAction);
      }
    });
    auto& dismiss = line.emplace<ui::GlyphButton>(ui::Glyph::Close, "Dismiss");
    dismiss.setAlign(ui::Align::Center, ui::Align::Center);
    dismiss.setOnClick([this, id = notification.id] { context_.notifications.dismiss(id); });
  }
  auto& clear = emplace<ui::Button>("Clear all", ui::ButtonStyle::Plain);
  clear.setOnClick([this] {
    if (const auto& current = context_.notifications.list()) {
      const auto copy = *current;
      for (const services::Notification& notification : copy) {
        context_.notifications.dismiss(notification.id);
      }
    }
  });
}

}  // namespace veyrune::screens
