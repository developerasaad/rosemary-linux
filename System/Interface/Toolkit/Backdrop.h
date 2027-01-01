// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkRect.h"

class SkCanvas;

namespace veyrune::toolkit {

// The backdrop of a presentation, drawn by the presentation itself right below
// what it shows, so that it always works on what lies under it then: a blur of
// what the canvas holds within bounds, and the appearance's dimming over that.
// depth says how far the presentation has come, from 0 to 1, and sigma is its
// material's blur from Graphics/Backdrop.h. blurs is false when the surface
// holds nothing below, as where the compositor blurs what lies behind it. Each
// frame draws it from what is below then, so it needs no cache.
void paintBackdrop(SkCanvas& canvas, const SkRect& bounds, const Appearance& appearance,
                   float depth, float sigma, bool blurs);

}  // namespace veyrune::toolkit
