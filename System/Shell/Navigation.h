// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Which screen is shown, from the user's gestures and the windows of the
// applications. No compositor or service is needed, so that it can be tested.
#pragma once

#include <cstdint>
#include <set>
#include <string_view>
#include <vector>

#include "Graphics/Toplevels.h"
#include "Services/Applications.h"

namespace veyrune::shell {

enum class Screen {
  Home,
  Application,  // the windows of the applications; the shell draws only its bars
  Switcher,
};

// Home hides when a window is activated and returns when the last one closes. A
// window that only gets the focus back, after a prompt or the lock screen had
// it, does not hide it.
class Navigation {
 public:
  Screen screen() const { return screen_; }
  // The windows to switch between: most recently used first, without dialogs.
  std::vector<graphics::Toplevel> running() const;

  // The windows of the compositor, after any change.
  void update(std::vector<graphics::Toplevel> toplevels);

  void goHome();
  void openSwitcher();
  // Back to what the switcher was opened from.
  void closeSwitcher();
  // The user chose this window.
  void show(std::uint64_t id);

 private:
  void use(std::uint64_t id);

  Screen screen_ = Screen::Home;
  Screen under_ = Screen::Home;  // what the switcher covers
  std::vector<graphics::Toplevel> toplevels_;
  std::vector<std::uint64_t> recent_;  // most recently used first
  std::set<std::uint64_t> fresh_;      // opened and not activated yet
  std::uint64_t activated_ = 0;        // the window that was activated last
  // The window behind the home screen or the switcher closed, and the
  // compositor activates another one, which the user did not ask for.
  bool refocus_ = false;
};

// The application that a window belongs to, by its app_id; null for none.
const services::ApplicationEntry* findApplication(
    const std::vector<services::ApplicationEntry>& entries, std::string_view appId);

}  // namespace veyrune::shell
