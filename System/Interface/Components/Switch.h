// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Foundation/Animator.h"
#include "Interface/Components/Pressable.h"

class SkCanvas;

namespace veyrune::toolkit {

// An on or off switch on its own, such as a dialog's for the whole of what it
// lists. It shows what it is told and asks for the change; it does not turn
// itself. Its knob travels as it is told.
class Switch final : public Pressable {
 public:
  explicit Switch(std::string label) : label_(std::move(label)) {}

  bool on() const { return on_; }
  // Moves the knob there, at once the first time.
  void setOn(bool on);
  void setOnToggle(std::function<void(bool)> callback) { toggled_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  bool onFrame(Time now) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void click() override;

 private:
  std::string label_;
  bool on_ = false;
  bool shown_ = false;  // told at least once
  Animator knob_{0, 0.002F};
  std::function<void(bool)> toggled_;
};

}  // namespace veyrune::toolkit
