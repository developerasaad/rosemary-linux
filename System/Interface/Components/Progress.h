// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Interface/Toolkit/View.h"

class SkCanvas;

namespace veyrune::toolkit {

// A thin bar for an operation of unknown length, animated while it is shown.
class ProgressBar final : public View {
 public:
  ProgressBar() { animate(); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  bool onFrame(Time now) override;
  Semantics semantics() const override { return {.role = Role::Text, .label = "Working"}; }

  // Starts or stops showing progress.
  void setActive(bool active);

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance&) override;

 private:
  float phase_ = 0;
  Time last_{};
  bool active_ = true;
};

// A thin bar filled to a known share of an operation.
class ProgressMeter final : public View {
 public:
  // From 0 to 1.
  void setValue(float value);
  float value() const { return value_; }
  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance&) override;

 private:
  float value_ = 0;
};

}  // namespace veyrune::toolkit
