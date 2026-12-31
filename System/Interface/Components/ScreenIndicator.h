// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "Interface/Toolkit/View.h"

class SkCanvas;

namespace veyrune::toolkit {

// The dots below a carousel.
class ScreenIndicator : public View {
 public:
  void setScreens(int current, int count);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  int current_ = 0;
  int count_ = 0;
};

}  // namespace veyrune::toolkit
