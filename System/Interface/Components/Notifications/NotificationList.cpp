// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Notifications/NotificationList.h"

#include <algorithm>
#include <string>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Notifications/TransferCard.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/SymbolButton.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Typography/Text.h"

namespace veyrune::interface {

NotificationList::NotificationList(Context& context)
    : toolkit::Linear(toolkit::Axis::Vertical, 8.0F), context_(context) {
  transfers_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  others_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  subscription_ = context_.notifications.changed().connect([this] { refresh(); });
  refresh();
}

void NotificationList::refresh() {
  const auto& list = context_.notifications.list();
  std::vector<services::Notification> rest;
  std::optional<services::Notification> transfers;
  if (list) {
    for (const services::Notification& each : *list) {
      // The one under way stands for the transfers, before any result of an
      // earlier batch.
      const bool ofTransfers =
          context_.operations && (each.kind == kTransfersKind || each.kind == kTransferResultKind);
      if (ofTransfers && (!transfers || (each.ongoing && !transfers->ongoing))) {
        if (transfers) {
          rest.push_back(std::move(*transfers));
        }
        transfers = each;
      } else {
        rest.push_back(each);
      }
    }
  }
  if (transfers) {
    if (!card_) {
      card_ = &transfers_->emplace<TransferCard>(context_);
    }
    card_->show(*transfers);
  } else if (card_) {
    card_ = nullptr;
    transfers_->clearChildren();
  }
  if (!shown_ || rest != *shown_ || shownBelowCard_ != transfers.has_value()) {
    rebuild(rest, transfers.has_value());
    shown_ = std::move(rest);
    shownBelowCard_ = transfers.has_value();
  }
}

void NotificationList::rebuild(const std::vector<services::Notification>& rest, bool card) {
  others_->clearChildren();
  if (rest.empty()) {
    if (!card) {
      auto& empty = others_->emplace<toolkit::Label>("No notifications", toolkit::TextRole::Label,
                                                     toolkit::ColorRole::TextSecondary);
      empty.setAlignment(toolkit::TextAlignment::Center);
      empty.setPreferredSize({0, 40});
    }
    return;
  }
  for (const services::Notification& notification : rest) {
    auto& panel = others_->emplace<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                                   toolkit::Insets{4, 4, 4, 4});
    auto& line = panel.emplace<toolkit::Linear>(toolkit::Axis::Horizontal);
    auto& row = line.emplace<toolkit::ListRow>(notification.summary.empty() ? notification.appName
                                                                            : notification.summary);
    row.setFlex(1);
    row.setSubtitle(notification.body.empty() ? notification.appName : notification.body);
    row.setOnClick(
        [this, id = notification.id, kind = notification.kind, actions = notification.actions] {
          // The question of a file operation is asked here, by its own dialog.
          if (kind == kConflictKind && context_.resolveOperation) {
            context_.resolveOperation(0);
            return;
          }
          // Where there is no card for it, a result still leads to the list.
          if (kind == kTransferResultKind && context_.showTransfers) {
            context_.notifications.dismiss(id);
            context_.showTransfers();
            return;
          }
          const bool open = std::any_of(actions.begin(), actions.end(), [](const auto& action) {
            return action.key == kDefaultAction;
          });
          if (open) {
            context_.notifications.invoke(id, kDefaultAction);
          }
        });
    if (!notification.ongoing) {
      auto& dismiss =
          line.emplace<toolkit::SymbolButton>(context_.images, "action/close", "Dismiss");
      dismiss.setAlign(toolkit::Align::Center, toolkit::Align::Center);
      dismiss.setOnClick([this, id = notification.id] { context_.notifications.dismiss(id); });
    }
  }
  if (std::any_of(rest.begin(), rest.end(),
                  [](const services::Notification& each) { return !each.ongoing; })) {
    auto& clear = others_->emplace<toolkit::Button>("Clear all", toolkit::ButtonStyle::Plain);
    clear.setOnClick([this] {
      if (const auto& current = context_.notifications.list()) {
        const auto copy = *current;
        for (const services::Notification& notification : copy) {
          context_.notifications.dismiss(notification.id);
        }
      }
    });
  }
}

}  // namespace veyrune::interface
