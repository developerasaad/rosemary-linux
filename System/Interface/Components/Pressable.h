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

// A view that a tap activates and that shows it is pressed. Held and let go, or
// right clicked, it asks for what else it offers; held and moved, it can be
// dragged (HoldRecognizer).
class Pressable : public View {
 public:
  void setOnClick(std::function<void()> callback) { clicked_ = std::move(callback); }
  // Called with where the finger, or the pointer, was, in surface coordinates.
  void setOnMenu(std::function<void(SkPoint)> callback) { menu_ = std::move(callback); }
  // Starts dragging the view's item with this touch.
  void setOnDrag(std::function<void(int)> callback) { drag_ = std::move(callback); }
  bool pressed() const { return pressed_; }
  // Held: a release asks for the menu, a movement drags.
  bool held() const { return hold_.held(); }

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
  HoldRecognizer hold_;
  Animator press_{0, 0.01F};
  bool pressed_ = false;
  std::function<void()> clicked_;
  std::function<void(SkPoint)> menu_;
  std::function<void(int)> drag_;
  foundation::Source holdTimer_;
};

}  // namespace veyrune::toolkit
