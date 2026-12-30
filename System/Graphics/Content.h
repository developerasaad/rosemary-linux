// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>

#include "Graphics/Input.h"
#include "include/core/SkPoint.h"
#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::graphics {

// What a compositor layer shows. All coordinates are logical and local to the
// layer. The calls arrive on the loop's thread.
class Content {
 public:
  virtual ~Content() = default;

  virtual void resize(SkISize size) = 0;
  // A frame is due. Animations advance here, from the frame time.
  virtual void frame(std::chrono::steady_clock::time_point now) = 0;
  virtual void paint(SkCanvas& canvas) = 0;
  virtual void touch(const TouchEvent& event) = 0;
  // Whether a touch at this point belongs to the layer; otherwise it reaches
  // what is below.
  virtual bool accepts(SkPoint) const { return true; }
};

}  // namespace veyrune::graphics
