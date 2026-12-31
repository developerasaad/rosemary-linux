// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

// A value from 0 to 1, set by dragging along it or tapping it.
class Slider : public View {
 public:
  explicit Slider(std::string label) : label_(std::move(label)) {}

  float value() const { return value_; }
  // The value of the system; ignored while the finger holds the slider.
  void setValue(float value);
  void setIcon(sk_sp<SkImage> icon);
  void setOnChange(std::function<void(float)> callback) { changed_ = std::move(callback); }
  // The finger let go, so that the owner may show the actual value again.
  void setOnRelease(std::function<void()> callback) { released_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  void change(float x);

  std::string label_;
  float value_ = 0;
  sk_sp<SkImage> icon_;
  std::function<void(float)> changed_;
  std::function<void()> released_;
  TapRecognizer tap_;
  DragRecognizer drag_{Axis::Horizontal, 4};
};

}  // namespace veyrune::toolkit
