// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>

#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {

// Lock, sleep, restart, power off and log out, as the content of a dialog. What
// each does, and whether it is confirmed first, is the root's to decide.
class PowerMenu final : public toolkit::Linear {
 public:
  enum class Action { Lock, Suspend, Restart, PowerOff, LogOut };
  struct Available {
    bool lock = false;
    bool suspend = false;
    bool restart = false;
    bool powerOff = false;
    bool logOut = false;
  };

  PowerMenu(Available available, std::function<void(Action)> chosen);
};

}  // namespace veyrune::interface
