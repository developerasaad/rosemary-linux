// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The blur behind what comes over the screen, such as a dialog or the shade. The
// interface blurs what its own surfaces show, and the compositor what lies behind
// them, with the same filter, so that the blur looks the same wherever it is drawn.
#pragma once

#include <algorithm>

#include "include/core/SkImageFilter.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkImageFilters.h"

namespace veyrune::graphics {

// The standard deviation of the blur at full strength, in logical pixels.
inline constexpr float kBackdropSigma = 10.0F;

// The blur at this strength, from 0 to 1; null when there is too little to see.
inline sk_sp<SkImageFilter> backdropFilter(float strength) {
  const float sigma = kBackdropSigma * std::clamp(strength, 0.0F, 1.0F);
  return sigma < 0.5F ? nullptr : SkImageFilters::Blur(sigma, sigma, SkTileMode::kClamp, nullptr);
}

}  // namespace veyrune::graphics
