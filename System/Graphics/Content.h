// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>

#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::graphics {

// What a layer that the compositor paints itself shows. All coordinates are logical
// and local to the layer. The calls arrive on the loop's thread.
class Content {
 public:
  virtual ~Content() = default;

  virtual void resize(SkISize size) = 0;
  // A frame is due. Animations advance here, from the frame time.
  virtual void frame(std::chrono::steady_clock::time_point now) = 0;
  virtual void paint(SkCanvas& canvas) = 0;
};

}  // namespace veyrune::graphics
