// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <vector>

#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Notifications/NotificationList.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The notifications of the shade, under the date. While the device is locked it
// shows only what the lock screen may, without actions.
class NotificationPanel final : public toolkit::View {
 public:
  explicit NotificationPanel(Context& context);

  void setDate(const std::string& date) { date_->setText(date); }
  void setLocked(bool locked);
  // What a locked device shows of the notifications, as the preference allows.
  void setLockedLines(const std::vector<std::string>& lines);
  // Drags that start above this, in the panel, move the shade; below, they
  // scroll the list.
  float dragLimit() const;
  // Whether the list can scroll no further down.
  bool listAtEnd() const;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  toolkit::Linear* column_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  NotificationList* list_ = nullptr;
  toolkit::Linear* lines_ = nullptr;
};

}  // namespace veyrune::interface
