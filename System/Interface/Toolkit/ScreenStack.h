// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one transition mechanism: screens are shown one at a time, and each change
// animates the incoming and the outgoing one together. Screens do not animate
// their own navigation.
#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "Foundation/Animator.h"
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
  // Ends a running transition at once.
  void settle() { finish(); }
  // Receives each screen that has left, to keep it; otherwise it is destroyed.
  void setOnLeft(std::function<void(std::unique_ptr<View>)> callback) {
    left_ = std::move(callback);
  }
  View* current() const { return current_; }

  bool clipsChildren() const override { return true; }
  bool onFrame(Time now) override;

 private:
  void apply();
  void finish();

  View* current_ = nullptr;
  View* leaving_ = nullptr;
  std::function<void(std::unique_ptr<View>)> left_;
  Transition transition_ = Transition::None;
  Animator progress_{0, 0.002F};
};

}  // namespace veyrune::toolkit
