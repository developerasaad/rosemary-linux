// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <utility>

#include "Foundation/Animator.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// A view that a tap activates and that shows it is pressed. A long press, or a
// right click, asks for what else it offers.
class Pressable : public View {
 public:
  void setOnClick(std::function<void()> callback) { clicked_ = std::move(callback); }
  // Called with where the finger, or the pointer, was, in surface coordinates.
  void setOnLongPress(std::function<void(SkPoint)> callback) { held_ = std::move(callback); }
  bool pressed() const { return pressed_; }
  EventResult handle(const TouchEvent& event) override;
  bool contextRequested(SkPoint point) override;
  bool onFrame(Time now) override;

 protected:
  // How far the press animation is, from 0 to 1.
  float pressDepth() const { return press_.value(); }
  // Runs the click callback; the view may not exist afterwards.
  virtual void click();

 private:
  void setPressed(bool pressed);

  TapRecognizer tap_;
  Animator press_{0, 0.01F};
  bool pressed_ = false;
  std::function<void()> clicked_;
  std::function<void(SkPoint)> held_;
  foundation::Source longPress_;
};

}  // namespace veyrune::toolkit
