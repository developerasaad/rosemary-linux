// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The look of a press and of an unavailable control, shared by the pressable
// components.
#pragma once

#include "Interface/Toolkit/Shapes.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {

// The opacity of an unavailable control.
inline constexpr float kDisabled = 0.4F;

inline SkColor shade(const View& view, SkColor color) {
  return view.enabled() ? color : withAlpha(color, kDisabled);
}

// Scales the canvas about the middle of the view, for a pressed control.
inline void press(SkCanvas& canvas, const View& view, const Appearance& appearance, float depth) {
  const float scale = 1 - (1 - appearance.motion.pressedScale) * depth;
  const float x = view.size().width() / 2;
  const float y = view.size().height() / 2;
  canvas.translate(x, y);
  canvas.scale(scale, scale);
  canvas.translate(-x, -y);
}

}  // namespace veyrune::toolkit
