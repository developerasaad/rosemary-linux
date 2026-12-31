// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/PowerMenu.h"

#include <utility>

#include "Interface/Components/Button.h"

namespace veyrune::interface {

PowerMenu::PowerMenu(Available available, std::function<void(Action)> chosen)
    : toolkit::Linear(toolkit::Axis::Vertical, 8.0F) {
  const auto add = [this, &chosen](bool wanted, const char* title, Action action) {
    if (!wanted) {
      return;
    }
    auto& button = emplace<toolkit::Button>(title, toolkit::ButtonStyle::Tonal);
    button.setOnClick([chosen, action] {
      const auto call = chosen;
      call(action);
    });
  };
  add(available.lock, "Lock", Action::Lock);
  add(available.suspend, "Sleep", Action::Suspend);
  add(available.restart, "Restart", Action::Restart);
  add(available.powerOff, "Power off", Action::PowerOff);
  add(available.logOut, "Log out", Action::LogOut);
}

}  // namespace veyrune::interface
