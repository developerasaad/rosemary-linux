// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>

#include "Services/Completion.h"
#include "Services/Signal.h"

namespace veyrune::services {

struct OnScreenKeyboardState {
  bool visible = false;

  bool operator==(const OnScreenKeyboardState&) const = default;
};

// Opens and closes the on-screen keyboard by hand, through the sm.puri.OSK0
// interface of Squeekboard.
class OnScreenKeyboard {
 public:
  OnScreenKeyboard();
  ~OnScreenKeyboard();

  // Empty while no keyboard is running.
  const std::optional<OnScreenKeyboardState>& state() const;
  Signal& changed();

  void setVisible(bool visible, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
