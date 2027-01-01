// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <vector>

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {

class TransferCard;

// The action that opening a notification invokes.
inline constexpr const char* kDefaultAction = "default";

// The notifications that are waiting, each dismissed or opened from its row. The
// transfers of file operations have a card of their own at the top, which stays
// as its progress changes.
class NotificationList final : public toolkit::Linear {
 public:
  explicit NotificationList(Context& context);

 private:
  void refresh();
  void rebuild(const std::vector<services::Notification>& rest, bool card);

  Context& context_;
  toolkit::Linear* transfers_ = nullptr;
  toolkit::Linear* others_ = nullptr;
  TransferCard* card_ = nullptr;
  // What others_ shows.
  std::optional<std::vector<services::Notification>> shown_;
  bool shownBelowCard_ = false;
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
