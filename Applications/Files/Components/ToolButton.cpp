// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Components/ToolButton.h"

#include "Interface/Components/Icon.h"
#include "Interface/Components/PressEffect.h"
#include "include/core/SkCanvas.h"

namespace veyrune::files {

void ToolButton::setSymbol(const std::string& symbol) {
  if (symbol != symbol_) {
    symbol_ = symbol;
    load();
  }
}

void ToolButton::load() {
  images_.symbol(slot_, symbol_, {}, kIcon, appearance().color(toolkit::ColorRole::TextPrimary),
                 [this](sk_sp<SkImage> image) {
                   icon_ = std::move(image);
                   invalidate();
                 });
}

void ToolButton::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  const int saved = canvas.save();
  toolkit::press(canvas, *this, appearance, pressDepth());
  if (!enabled()) {
    canvas.saveLayerAlphaf(nullptr, toolkit::kDisabled);
  }
  if (icon_) {
    toolkit::drawImage(canvas, icon_,
                       SkRect::MakeXYWH((size().width() - kIcon) / 2, (size().height() - kIcon) / 2,
                                        kIcon, kIcon));
  }
  canvas.restoreToCount(saved);
}

}  // namespace veyrune::files
