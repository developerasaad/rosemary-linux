// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Role.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct NotificationAction {
  std::string key;
  std::string label;

  bool operator==(const NotificationAction&) const = default;
};

// The text of a notification is made safe to show and limited in length. It is
// plain text: markup is not interpreted.
struct Notification {
  std::uint32_t id = 0;
  std::string appName;
  std::string appIcon;       // a theme name or a path, as sent
  std::string desktopEntry;  // the desktop file id without ".desktop", as sent
  std::string summary;
  std::string body;
  std::vector<NotificationAction> actions;
  bool critical = false;
  // Work under way, such as a transfer: it stays until its sender closes it,
  // makes no banner and cannot be swiped away.
  bool ongoing = false;
  int progress = -1;      // of 100, from the "value" hint; -1 for none
  std::string kind = {};  // Veyrune's x-veyrune-kind hint, for a presentation of its own
  bool operator==(const Notification&) const = default;
};

// The org.freedesktop.Notifications server: keeps the notifications to be shown
// as banners until they expire or are dismissed. Images are not kept.
class Notifications {
 public:
  // The system's process is the notification server. An application's object shows
  // the server's list and asks it to change.
  explicit Notifications(foundation::MainLoop& loop, Role role = Role::System);
  ~Notifications();

  // Newest first. Empty while another program owns the service's name.
  const std::optional<std::vector<Notification>>& list() const;
  Signal& changed();

  void dismiss(std::uint32_t id);
  // Tells the sender that the user chose an action, and closes the notification.
  void invoke(std::uint32_t id, const std::string& actionKey);
  // How the server gets a token to send with an action, so that the sender may
  // raise its window.
  using ActivationTokens = std::function<void(std::function<void(const std::string& token)>)>;
  void setActivationTokens(ActivationTokens tokens);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
