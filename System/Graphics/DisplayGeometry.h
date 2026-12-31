// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one model of an output's usable area, in logical pixels: the opening of the
// display, such as a camera, and the regions that the status bar, an application's
// header, its content and the keyboard get.
#pragma once

#include <algorithm>
#include <cmath>

#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

struct DisplayGeometry {
  SkISize size = SkISize::MakeEmpty();
  SkIRect opening = SkIRect::MakeEmpty();
  // The heights the interface wants for its bars.
  int barHeight = 0;
  int headerHeight = 0;

  // An opening given in panel pixels, rounded outwards so that no content reaches
  // into it.
  static SkIRect logicalOpening(const SkIRect& pixels, float scale) {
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
  SkIRect statusBar() const {
    return SkIRect::MakeWH(size.width(), std::max(barHeight, opening.bottom()));
  }
  SkIRect header() const {
    return SkIRect::MakeXYWH(0, statusBar().bottom(), size.width(), headerHeight);
  }
  SkIRect keyboard(int height) const {
    return SkIRect::MakeXYWH(0, size.height() - height, size.width(), height);
  }
  // The whole display above a keyboard of this height.
  SkIRect screen(int keyboardHeight) const {
    return SkIRect::MakeWH(size.width(), std::max(size.height() - keyboardHeight, 0));
  }
  // Where an application's window goes: below the header, above the keyboard.
  SkIRect application(int keyboardHeight) const {
    return SkIRect::MakeLTRB(0, header().bottom(), size.width(),
                             std::max(header().bottom(), size.height() - keyboardHeight));
  }
};

}  // namespace veyrune::graphics
