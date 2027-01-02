// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The indicator of the back gesture: a pill that grows out of the edge with the
// finger, comes off it as a circle once releasing would go back, and then leaves
// for the edge again or pops away. Its shapes and their order are those of
// Android's back panel (LineageOS SystemUI, BackPanelController), drawn with
// Skia in Veyrune's colours on a small layer of its own above everything but the
// lock.
#pragma once

#include <array>
#include <chrono>

#include "Foundation/Animator.h"
#include "Graphics/Content.h"
#include "include/core/SkColor.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::graphics {

class SceneLayer;

class BackPanel final : public Content {
 public:
  // The appearance's colours: at rest, and armed.
  struct Colors {
    SkColor surface = 0xFF2D3035;
    SkColor onSurface = 0xFFF2EFE9;
    SkColor accent = 0xFFF09366;
    SkColor onAccent = 0xFF1C120D;
  };

  // What the indicator looks like for a finger's travel, in logical pixels.
  struct Shape {
    float margin = 0;  // between the edge and the pill
    float width = 0;
    float height = 0;
    float edgeCorner = 0;  // the corners at the screen's edge, and away from it
    float farCorner = 0;
    float arrowLength = 0;  // along the swipe, and half across it
    float arrowHeight = 0;
    float arrowAlpha = 0;
  };

  // The layer's size: the widest pill and its shadow.
  static constexpr int kExtent = 104;

  // The shape that follows the finger. Armed, it resists going further.
  static Shape shape(float travel, bool armed);
  // Where its centre stays for a finger that went down at downY and is at y:
  // above the finger, which follows with resistance, and clear of the ends.
  static float centre(float downY, float y, float height);

  void attach(SceneLayer& layer) { layer_ = &layer; }
  void setColors(const Colors& colors);
  // A finger that went down at an edge of a display this size was claimed.
  void begin(bool fromLeft, float downY, SkISize screen);
  void pull(float travel, float y, bool armed);
  // It lifted; committed if that went back.
  void release(bool committed);
  // Gone at once, as when the session locks.
  void hide();
  bool active() const { return pulling_; }

  void resize(SkISize) override {}
  void frame(std::chrono::steady_clock::time_point now) override;
  void paint(SkCanvas& canvas) override;

 private:
  enum Value {
    Margin,
    Width,
    Height,
    EdgeCorner,
    FarCorner,
    ArrowLength,
    ArrowHeight,
    ArrowAlpha,
    Armed,  // from the resting colours to the armed ones
    Scale,
    Alpha,
    Y,
    kValues
  };

  void aim(const Shape& shape, const foundation::Curve& curve);
  void arm(bool armed);
  void place();
  void changed();

  SceneLayer* layer_ = nullptr;
  Colors colors_;
  std::array<foundation::Animator, kValues> values_;
  SkISize screen_ = SkISize::MakeEmpty();
  bool fromLeft_ = true;
  float downY_ = 0;
  bool pulling_ = false;  // a finger holds it
  bool shown_ = false;    // or it is still leaving
  bool armed_ = false;
};

}  // namespace veyrune::graphics
