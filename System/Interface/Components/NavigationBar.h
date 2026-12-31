// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The gesture navigation handle at the bottom edge. The compositor recognizes the
// swipes over it; this only draws it.
#pragma once

#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

class NavigationBar final : public toolkit::View {
 public:
  static constexpr int kHeight = 24;

  // Over an application the bar is filled, so that the handle stands out.
  void setFilled(bool filled);
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 private:
  bool filled_ = false;
};

}  // namespace veyrune::interface
