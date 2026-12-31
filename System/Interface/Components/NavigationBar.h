// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The gesture navigation handle at the bottom edge. The compositor recognizes the
// swipes over it; this only draws it.
#pragma once

#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

class NavigationBar final : public toolkit::View {
 public:
  static constexpr int kHeight = 24;

  // What the handle is drawn over, for its contrast.
  void setTone(toolkit::BarTone tone);
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 private:
  toolkit::BarTone tone_ = toolkit::BarTone::Appearance;
};

}  // namespace veyrune::interface
