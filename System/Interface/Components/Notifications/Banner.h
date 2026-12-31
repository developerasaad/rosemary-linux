// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/Notifications/NotificationList.h"
#include "Interface/Toolkit/View.h"
#include "Services/Notifications/Notifications.h"

namespace veyrune::interface {

// A notification below the status bar: tapped to open it, swiped up to dismiss
// it, with buttons for its other actions.
class Banner final : public toolkit::View {
 public:
  static constexpr float kMargin = 8;
  static constexpr float kIconSize = 32;
  // Buttons for at most this many actions.
  static constexpr std::size_t kActions = 2;
  void setNotification(const services::Notification& notification);
  void setIcon(sk_sp<SkImage> icon);
  // The height that the surface needs.
  float height() const;

  void setOnOpen(std::function<void()> callback) { opened_ = std::move(callback); }
  void setOnDismiss(std::function<void()> callback) { dismissed_ = std::move(callback); }
  void setOnAction(std::function<void(const std::string&)> callback) {
    action_ = std::move(callback);
  }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  toolkit::Icon* icon_ = nullptr;
  bool actions_ = false;
  std::function<void()> opened_;
  std::function<void()> dismissed_;
  std::function<void(const std::string&)> action_;
};

}  // namespace veyrune::interface
