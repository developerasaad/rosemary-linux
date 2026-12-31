// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Screens shown one at a time. Between a screen and a deeper one, the deeper lies
// opaque over the other and slides in from the end or out to it, while the one
// below trails it. Together they cover the stack at every frame, so that nothing
// behind it ever shows. How it moves is its owner's choice: an application and
// the system each design their own.
#pragma once

#include <functional>
#include <memory>
#include <utility>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// The motion of a stack's screens.
struct ScreenMotion {
  foundation::Curve curve = foundation::Curve::spring(0.35F, 1.0F);
  // How far the screen below trails, as a share of the width: from 0 to below 1.
  float parallax = 0.3F;
  // How much the screen below darkens as it is covered, from 0 to 1.
  float shade = 0.0F;
};

enum class Transition {
  None,
  Forward,  // deeper
  Back,     // shallower
};

class ScreenStack final : public View {
 public:
  explicit ScreenStack(ScreenMotion motion = {}) : motion_(motion) {}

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
  class Shade;

  void apply();
  void finish();

  ScreenMotion motion_;
  View* current_ = nullptr;
  View* leaving_ = nullptr;
  Shade* shade_ = nullptr;  // between the two, while they move
  std::function<void(std::unique_ptr<View>)> left_;
  Transition transition_ = Transition::None;
  Animator progress_{0, 0.002F};
};

}  // namespace veyrune::toolkit
