// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Toolkit/Backdrop.h"

#include <algorithm>

#include "Graphics/Backdrop.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {

void paintBackdrop(SkCanvas& canvas, const SkRect& bounds, const Appearance& appearance,
                   float depth, float sigma, bool blurs) {
  const float part = std::clamp(depth, 0.0F, 1.0F);
  if (part <= 0) {
    return;
  }
  // The filter works in the canvas's own units, which are logical pixels.
  const sk_sp<SkImageFilter> filter =
      blurs ? graphics::backdropFilter(sigma * part, bounds) : nullptr;
  if (filter) {
    // The blurred copy replaces what it was made from, so that nothing doubles.
    SkPaint replace;
    replace.setBlendMode(SkBlendMode::kSrc);
    canvas.save();
    canvas.clipRect(bounds);
    canvas.saveLayer(SkCanvas::SaveLayerRec(&bounds, &replace, filter.get(), 0));
    canvas.restore();
    canvas.restore();
  }
  SkPaint dim;
  dim.setColor(appearance.color(ColorRole::Scrim));
  dim.setAlphaf(dim.getAlphaf() * part);
  canvas.drawRect(bounds, dim);
}

}  // namespace veyrune::toolkit
