// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <deque>

#include "include/core/SkRegion.h"
#include "include/core/SkSize.h"

namespace veyrune::graphics {

// The buffer size of a surface of this logical size at scale120 / 120, rounded
// half away from zero as wp_fractional_scale_v1 requires.
SkISize bufferSize(SkISize logical, int scale120);

// The buffer pixels that a logical region touches, rounded outwards and clipped
// to the surface.
SkRegion toBufferRegion(const SkRegion& logical, SkISize logicalSize, SkISize pixels);

// Remembers the damage of recent frames, so that a reused buffer is brought up to
// date by repainting only what changed since it was last shown.
class DamageHistory {
 public:
  static constexpr std::size_t kFrames = 4;

  // What to repaint into a buffer of the given age, for a frame that changes
  // damage. The age is the number of frames since the buffer's content was shown,
  // as EGL_EXT_buffer_age counts it; 0 means the content is unknown. The damage
  // is recorded for later frames.
  SkRegion repaintFor(const SkRegion& damage, int age, SkISize pixels);
  // Forgets the recorded frames, for buffers that are replaced.
  void clear() { frames_.clear(); }

 private:
  std::deque<SkRegion> frames_;  // newest first
};

}  // namespace veyrune::graphics
