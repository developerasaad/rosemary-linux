// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The opening of the display, such as a camera, in logical pixels, and the status
// bar around it. The other regions, the navigation area, the keyboard and the
// applications, follow from the exclusive zones of the interface's surfaces.
#pragma once

#include <algorithm>
#include <cmath>

#include "include/core/SkRect.h"

namespace veyrune::graphics {

// An opening given in panel pixels, rounded outwards so that no content reaches
// into it.
inline SkIRect logicalOpening(const SkIRect& pixels, float scale) {
  if (pixels.isEmpty() || scale <= 0) {
    return SkIRect::MakeEmpty();
  }
  return SkIRect::MakeLTRB(
      static_cast<int>(std::floor(static_cast<float>(pixels.left()) / scale)),
      static_cast<int>(std::floor(static_cast<float>(pixels.top()) / scale)),
      static_cast<int>(std::ceil(static_cast<float>(pixels.right()) / scale)),
      static_cast<int>(std::ceil(static_cast<float>(pixels.bottom()) / scale)));
}

// The status bar is at least as tall as the opening reaches.
inline int statusBarHeight(int barHeight, const SkIRect& opening) {
  return std::max(barHeight, static_cast<int>(opening.bottom()));
}

}  // namespace veyrune::graphics
