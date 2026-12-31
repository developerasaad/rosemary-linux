// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one transition mechanism: screens are shown one at a time, and each change
// animates the incoming and the outgoing one together. Screens do not animate
// their own navigation.
#pragma once

#include <memory>

#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

enum class Transition {
  None,
  Forward,  // deeper: from the end
  Back,     // shallower: from the start
  Open,     // rises over what was shown
  Close,    // falls away, revealing what was below
};

class ScreenStack final : public View {
 public:
  // Shows screen. A transition that is still running is finished first, so that
  // the next one starts at once.
  View& show(std::unique_ptr<View> screen, Transition transition);
  View* current() const { return current_; }

  bool clipsChildren() const override { return true; }
  bool onFrame(Time now) override;

 private:
  void apply();
  void finish();

  View* current_ = nullptr;
  View* leaving_ = nullptr;
  Transition transition_ = Transition::None;
  Animator progress_{0, 0.002F};
};

}  // namespace veyrune::toolkit
