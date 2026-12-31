// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {

// The action that opening a notification invokes.
inline constexpr const char* kDefaultAction = "default";

// The notifications that are waiting, each dismissed or opened from its row.
class NotificationList final : public toolkit::Linear {
 public:
  explicit NotificationList(Context& context);

 private:
  void refresh();

  Context& context_;
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
