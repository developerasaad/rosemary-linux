// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The screen behind the recents cards, as on Android: the compositor draws and
// moves the cards; this shows the background, "Clear all" and the empty state.
#pragma once

#include <functional>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkRect.h"

namespace veyrune::interface {

class Recents final : public toolkit::View {
 public:
  // bottomInset keeps the button clear of the navigation area.
  Recents(float bottomInset, std::function<void()> clearAll);

  void setEmpty(bool empty);
  // How much of recents shows, from 0 to 1, as the compositor brings it in.
  void setProgress(float shown);
  // Where the cards go, on a screen of this size.
  static SkIRect cardArea(SkISize screen, float topInset, float bottomInset);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  float bottomInset_;
  toolkit::Label* empty_ = nullptr;
  toolkit::Button* clear_ = nullptr;
};

}  // namespace veyrune::interface
