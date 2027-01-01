// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/Signal.h"

namespace veyrune::services {

struct PreferenceState {
  int wallpaper = 0;
  int lockSeconds = 60;  // of inactivity before the screen turns off and locks
  bool hour24 = true;
  bool lockNotifications = false;  // show their text on the lock screen
  // Show hidden files wherever Veyrune lists files. A choice of presentation
  // only: operations on folders include everything in them.
  bool showHidden = false;
  // The items of the home screen in the order the user put them, by their
  // identifiers; others follow in the usual order. Bounded by kHomeOrder.
  std::vector<std::string> homeOrder = {};
  static constexpr std::size_t kHomeOrder = 512;

  bool operator==(const PreferenceState&) const = default;
};

// The user's own choices for the interface, kept in a key file. A missing or bad
// file or value gives the default. The theme is the device's: see Theme.h.
class Preferences {
 public:
  explicit Preferences(std::filesystem::path file);
  // ~/.config/veyrune/preferences.ini.
  static std::filesystem::path userFile();

  const PreferenceState& state() const { return state_; }
  Signal& changed() { return changed_; }
  // Changes what change sets, on the preferences as the file has them now, so
  // that no other process's newer choice is undone; saves and announces them.
  void update(const std::function<void(PreferenceState&)>& change);
  // Follows the file, so that a change by another process is announced too.
  void watch();

 private:
  PreferenceState read() const;
  struct Monitor;
  std::filesystem::path file_;
  PreferenceState state_;
  Signal changed_;
  std::shared_ptr<Monitor> monitor_;
};

}  // namespace veyrune::services
