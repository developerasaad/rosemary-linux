// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the root hands to every screen: the system services, which are the one
// source of truth, the shared dialogs and the icons.
#pragma once

#include <functional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Interface/Presentation/Dialogs.h"
#include "Services/Applications.h"
#include "Services/Audio.h"
#include "Services/Authentication/Password.h"
#include "Services/Bluetooth.h"
#include "Services/Display.h"
#include "Services/Login.h"
#include "Services/Network.h"
#include "Services/Notifications.h"
#include "Services/Power.h"
#include "Services/Preferences.h"
#include "Services/SystemSettings.h"
#include "UI/Images.h"

namespace veyrune::screens {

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
  auth::PasswordChange& password;
  ui::Dialogs& dialogs;
  Images& images;
  // Shows a short message over whatever is in front.
  std::function<void(std::string)> message;

  // A completion that shows why an operation failed.
  services::Completion report(std::string what) const {
    return [show = message, what = std::move(what)](const foundation::Result<void>& result) {
      if (!result && show) {
        show(what + ": " + result.error().message);
      }
    };
  }
};

}  // namespace veyrune::screens
