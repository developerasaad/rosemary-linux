// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/SymbolButton.h"

#include <utility>

#include "Interface/Components/Icon.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {

void SymbolButton::setSymbol(const std::string& symbol) {
  if (symbol != symbol_) {
    symbol_ = symbol;
    load();
  }
}

void SymbolButton::load() {
  images_.symbol(slot_, symbol_, {}, kSymbol, appearance().color(ColorRole::TextPrimary),
                 [this](sk_sp<SkImage> image) {
                   if (image != image_) {
                     image_ = std::move(image);
                     invalidate();
                   }
                 });
}

void SymbolButton::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const int saved = canvas.save();
  press(canvas, *this, appearance, pressDepth());
  if (!enabled()) {
    canvas.saveLayerAlphaf(nullptr, kDisabled);
  }
  if (pressDepth() > 0) {
    fillRect(canvas, localBounds(), size().height() / 2,
             withAlpha(appearance.color(ColorRole::TextPrimary), 0.12F * pressDepth()));
  }
  drawImage(canvas, image_,
            SkRect::MakeXYWH((size().width() - kSymbol) / 2, (size().height() - kSymbol) / 2,
                             kSymbol, kSymbol));
  canvas.restoreToCount(saved);
}

}  // namespace veyrune::toolkit
