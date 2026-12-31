// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Backdrop.h"

#include "Graphics/Backdrop.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {

void blurBackdrop(SkCanvas& canvas, const SkRect& bounds, float strength) {
  const sk_sp<SkImageFilter> filter = graphics::backdropFilter(strength);
  if (!filter) {
    return;
  }
  // The blurred copy replaces what it was made from, so that nothing doubles.
  SkPaint replace;
  replace.setBlendMode(SkBlendMode::kSrc);
  canvas.save();
  canvas.clipRect(bounds);
  canvas.saveLayer(SkCanvas::SaveLayerRec(&bounds, &replace, filter.get(), 0));
  canvas.restore();
  canvas.restore();
}

}  // namespace veyrune::toolkit
