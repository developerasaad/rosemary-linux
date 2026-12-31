// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <utility>

#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// The press handling of buttons, tiles and rows.
class Pressable : public View {
 public:
  void setOnClick(std::function<void()> callback) { clicked_ = std::move(callback); }
  bool pressed() const { return pressed_; }

  EventResult handle(const TouchEvent& event) override;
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
};

}  // namespace veyrune::toolkit
