// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>

#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::screens {

// Lock, sleep, restart, power off and log out. What each does, and whether it is
// confirmed first, is the root's to decide.
class PowerMenu final : public ui::View {
 public:
  enum class Action { Lock, Suspend, Restart, PowerOff, LogOut };
  struct Available {
    bool lock = false;
    bool suspend = false;
    bool restart = false;
    bool powerOff = false;
    bool logOut = false;
  };

  PowerMenu(Available available, std::function<void(Action)> chosen, std::function<void()> close);

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  ui::Panel* card_ = nullptr;
  std::function<void()> close_;
  ui::TapRecognizer tap_;
};

}  // namespace veyrune::screens
