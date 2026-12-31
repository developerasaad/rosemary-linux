// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/NavigationBar.h"

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::interface {

namespace {

constexpr float kHandleWidth = 108;
constexpr float kHandleHeight = 4;

}  // namespace

void NavigationBar::setFilled(bool filled) {
  if (filled != filled_) {
    filled_ = filled;
    invalidate();
  }
}

void NavigationBar::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  if (filled_) {
    SkPaint background;
    background.setColor(appearance.color(toolkit::ColorRole::Background));
    canvas.drawRect(localBounds(), background);
  }
  const SkRect handle =
      SkRect::MakeXYWH((size().width() - kHandleWidth) / 2, (size().height() - kHandleHeight) / 2,
                       kHandleWidth, kHandleHeight);
  toolkit::fillRect(canvas, handle, kHandleHeight / 2,
                    toolkit::withAlpha(appearance.color(toolkit::ColorRole::TextPrimary), 0.7F));
}

}  // namespace veyrune::interface
