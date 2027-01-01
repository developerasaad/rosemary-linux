// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The backdrop materials: what a presentation does to what lies below it. The
// interface blurs what its own surfaces show and the compositor what lies behind
// them, both with these values and the same Gaussian, so that the result looks
// the same wherever it is drawn. Lengths are in logical pixels.
#pragma once

#include <algorithm>

#include "include/core/SkImageFilter.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkImageFilters.h"

namespace veyrune::graphics {

// The standard deviation of each material's blur once it is fully there. A dialog
// is small and what is around it should stay readable; the shade covers the
// screen and its own content is read over it.
inline constexpr float kDialogBlurSigma = 8.0F;
inline constexpr float kShadeBlurSigma = 12.0F;
// The strongest of them, which the compositor is asked for as a share of.
inline constexpr float kStrongestBlurSigma = kShadeBlurSigma;
// A blur narrower than this is not worth a pass, in pixels of the target.
inline constexpr float kLeastBlur = 0.5F;

// A Gaussian of this standard deviation, in the units of what it filters, that
// repeats the edge pixels of bounds; null when there is too little to see.
inline sk_sp<SkImageFilter> backdropFilter(float sigma, const SkRect& bounds) {
  return sigma < kLeastBlur
             ? nullptr
             : SkImageFilters::Blur(sigma, sigma, SkTileMode::kClamp, nullptr, bounds);
}

// How far a pulled panel has brought its backdrop in, for how far it is open:
// there by half way, starting gently, as Android's shade does.
inline float pulledBackdrop(float expansion) {
  const float part = std::clamp(expansion * 2, 0.0F, 1.0F);
  return part * part * (3 - 2 * part);
}

}  // namespace veyrune::graphics
