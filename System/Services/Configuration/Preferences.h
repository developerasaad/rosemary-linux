// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <filesystem>
#include <string>

#include "Foundation/Signal.h"

namespace veyrune::services {

struct PreferenceState {
  bool dark = true;
  int wallpaper = 0;
  int lockSeconds = 60;  // of inactivity before the screen turns off and locks
  bool hour24 = true;
  bool lockNotifications = false;  // show their text on the lock screen

  bool operator==(const PreferenceState&) const = default;
};

// The user's choices for the interface, kept in a key file. A missing or bad
// file or value gives the default.
class Preferences {
 public:
  explicit Preferences(std::filesystem::path file);
  // ~/.config/veyrune/preferences.ini.
  static std::filesystem::path userFile();

  const PreferenceState& state() const { return state_; }
  Signal& changed() { return changed_; }
  // Saves and announces the new state.
  void set(const PreferenceState& state);

 private:
  std::filesystem::path file_;
  PreferenceState state_;
  Signal changed_;
};

}  // namespace veyrune::services
