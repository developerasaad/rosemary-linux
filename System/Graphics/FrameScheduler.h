// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include "include/core/SkRect.h"
#include "include/core/SkRegion.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

// Decides when a surface draws: only when something changed or an animation asked
// for a frame, and only after the compositor finished the previous frame. While
// the compositor sends no frame callbacks, as for a display that is off, nothing
// is drawn and damage accumulates.
class FrameScheduler {
 public:
  // A surface of this logical size, all of it damaged; empty while unmapped.
  void resize(SkISize size);
  // Damage in logical coordinates, clipped to the surface.
  void damage(const SkIRect& rect);
  void damageAll() { damage(SkIRect::MakeSize(size_)); }
  // Asks for another frame, for a running animation.
  void requestFrame() { frameRequested_ = true; }

  // True when a frame should be drawn now.
  bool ready() const {
    return !size_.isEmpty() && !waiting_ && (frameRequested_ || !damage_.isEmpty());
  }
  bool damaged() const { return !damage_.isEmpty(); }
  bool frameRequested() const { return frameRequested_; }
  SkRegion takeDamage();
  void takeFrameRequest() { frameRequested_ = false; }

  // A frame callback was requested, and then arrived.
  void waitForFrame() { waiting_ = true; }
  void frameDone() { waiting_ = false; }

 private:
  // Above this many intervals the damage is replaced by its bounding box.
  static constexpr int kMaxComplexity = 64;

  SkISize size_ = SkISize::MakeEmpty();
  SkRegion damage_;
  bool frameRequested_ = false;
  bool waiting_ = false;
};

}  // namespace veyrune::graphics
