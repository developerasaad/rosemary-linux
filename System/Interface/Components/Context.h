// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the root hands to every screen: the system services, which are the one
// source of truth, the shared dialogs and menus, and the icons.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Menu.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Services/Applications/Applications.h"
#include "Services/Audio/Audio.h"
#include "Services/Authentication/Password.h"
#include "Services/Configuration/Preferences.h"
#include "Services/Configuration/SystemSettings.h"
#include "Services/Configuration/Theme.h"
#include "Services/Display/Display.h"
#include "Services/Network/Bluetooth.h"
#include "Services/Network/Network.h"
#include "Services/Notifications/Notifications.h"
#include "Services/Power/Login.h"
#include "Services/Power/Power.h"
#include "Services/Storage/FileOperations.h"

namespace veyrune::interface {

struct Context {
  foundation::MainLoop& loop;
  services::Applications& applications;
  services::Network& network;
  services::Audio& audio;
  services::Power& power;
  services::Display& backlight;
  services::Bluetooth& bluetooth;
  services::Login& login;
  services::Notifications& notifications;
  services::SystemSettings& system;
  services::Preferences& preferences;
  services::SystemTheme& theme;
  auth::PasswordChange& password;
  toolkit::Dialogs& dialogs;
  toolkit::Menus& menus;
  Images& images;
  // Shows a short message over whatever is in front.
  std::function<void(std::string)> message;
  // The file operations, where their notifications are shown with controls.
  services::FileOperations* operations = nullptr;
  // Asks the question of an operation awaiting a decision; 0 for any.
  std::function<void(std::uint64_t)> resolveOperation = {};
  // Opens the list of file operations, such as from the result of one.
  std::function<void()> showTransfers = {};

  // A completion that shows why an operation failed.
  services::Completion report(std::string what) const {
    return [show = message, what = std::move(what)](const foundation::Result<void>& result) {
      if (!result && show) {
        show(what + ": " + result.error().message);
      }
    };
  }
};

}  // namespace veyrune::interface
