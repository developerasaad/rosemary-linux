// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Graphics/Compositor/BackPanel.h"

#include <algorithm>
#include <cmath>

#include "Graphics/Compositor/Gestures.h"
#include "Graphics/Compositor/Server.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"

namespace veyrune::graphics {
namespace {

using foundation::Curve;

// Lengths in logical pixels, as Android's in dp.
constexpr float kRestHeight = 48;
// The pill sits above the finger, which would otherwise cover it.
constexpr float kFingerOffset = 64;
constexpr float kFollow = 110;  // the furthest it moves from there
constexpr float kEndMargin = 64;
// The travel past the trigger over which the resistance builds up.
constexpr float kStretchReach = 120;
constexpr float kArrowStroke = 2.5F;
constexpr float kShadowBlur = 5;
constexpr float kShadowDrop = 2;

// The pill follows the finger closely, and pops as it arms.
const Curve kPull = Curve::spring(0.12F, 1.0F);
const Curve kPop = Curve::spring(0.3F, 0.65F);
const Curve kColor = Curve::timed(0.1F);
const Curve kLeave = Curve::spring(0.25F, 1.0F);
// Slow to start, so that an armed pill is seen before it goes.
const Curve kCommit = Curve::eased(0.24F, 0.6F, 0.0F, 1.0F, 1.0F);

float lerp(float from, float to, float part) { return from + (to - from) * part; }

SkColor mix(SkColor from, SkColor to, float part) {
  const auto channel = [part](unsigned a, unsigned b) {
    return static_cast<unsigned>(std::lround(
        std::clamp(lerp(static_cast<float>(a), static_cast<float>(b), part), 0.0F, 255.0F)));
  };
  return SkColorSetARGB(
      channel(SkColorGetA(from), SkColorGetA(to)), channel(SkColorGetR(from), SkColorGetR(to)),
      channel(SkColorGetG(from), SkColorGetG(to)), channel(SkColorGetB(from), SkColorGetB(to)));
}

}  // namespace

BackPanel::Shape BackPanel::shape(float travel, bool armed) {
  if (armed) {
    const float past = std::max(travel - BackGesture::kTrigger, 0.0F);
    const float stretch = 1 - std::exp(-past / kStretchReach);
    return {.margin = 14 + 4 * stretch,
            .width = kRestHeight + 12 * stretch,
            .height = kRestHeight,
            .edgeCorner = kRestHeight / 2,
            .farCorner = kRestHeight / 2,
            .arrowLength = 6.4F - 0.8F * stretch,
            .arrowHeight = 7.2F + 0.8F * stretch,
            .arrowAlpha = 1};
  }
  const float part = std::clamp(travel / BackGesture::kTrigger, 0.0F, 1.0F);
  const float out = 1 - (1 - part) * (1 - part);
  return {.margin = 4,
          .width = 44 * out,
          .height = lerp(kRestHeight, 46, out),
          .edgeCorner = lerp(6, 16, out),
          .farCorner = lerp(6, 20, out),
          .arrowLength = lerp(8.6F, 8, out),
          .arrowHeight = lerp(5, 5.6F, out),
          .arrowAlpha = std::clamp((part - 0.25F) / 0.6F, 0.0F, 1.0F)};
}

float BackPanel::centre(float downY, float y, float height) {
  const float moved = y - downY;
  const float follow =
      std::copysign(kFollow * (1 - std::exp(-std::abs(moved) / (2 * kFollow))), moved);
  return std::clamp(downY - kFingerOffset + follow, kEndMargin,
                    std::max(height - kEndMargin, kEndMargin));
}

void BackPanel::setColors(const Colors& colors) {
  colors_ = colors;
  changed();
}

void BackPanel::begin(bool fromLeft, float downY, SkISize screen) {
  fromLeft_ = fromLeft;
  downY_ = downY;
  screen_ = screen;
  pulling_ = shown_ = true;
  armed_ = false;
  // Whatever was still leaving is replaced where this one starts.
  const Shape at = shape(0, false);
  const std::array<float, kValues> start = {
      at.margin,
      at.width,
      at.height,
      at.edgeCorner,
      at.farCorner,
      at.arrowLength,
      at.arrowHeight,
      0,
      0,
      0.98F,
      1,
      centre(downY, downY, static_cast<float>(screen.height()))};
  for (std::size_t i = 0; i < values_.size(); ++i) {
    const bool share = i == ArrowAlpha || i == Armed || i == Scale || i == Alpha;
    values_[i] = foundation::Animator(start[i], share ? 0.005F : 0.25F);
  }
  place();
  if (layer_) {
    layer_->setVisible(true);
  }
  changed();
}

void BackPanel::aim(const Shape& to, const Curve& curve) {
  const std::array<float, 8> targets = {to.margin,      to.width,     to.height,
                                        to.edgeCorner,  to.farCorner, to.arrowLength,
                                        to.arrowHeight, to.arrowAlpha};
  for (std::size_t i = 0; i < targets.size(); ++i) {
    // What already heads there keeps its course.
    if (values_[i].target() != targets[i]) {
      values_[i].to(targets[i], curve);
    }
  }
}

void BackPanel::pull(float travel, float y, bool armed) {
  if (!pulling_) {
    return;
  }
  arm(armed);
  aim(shape(travel, armed), armed ? kPop : kPull);
  const float at = centre(downY_, y, static_cast<float>(screen_.height()));
  if (values_[Y].target() != at) {
    values_[Y].to(at, kPull);
  }
  changed();
}

void BackPanel::arm(bool armed) {
  if (armed == armed_) {
    return;
  }
  armed_ = armed;
  values_[Armed].to(armed ? 1.0F : 0.0F, kColor);
  if (armed) {
    values_[Scale].set(0.9F);
  }
  values_[Scale].to(armed ? 1.0F : 0.98F, kPop);
}

void BackPanel::release(bool committed) {
  if (!pulling_) {
    return;
  }
  // A flick goes back before the trigger is reached: it is shown armed as it
  // goes.
  if (committed && !armed_) {
    arm(true);
    aim(shape(BackGesture::kTrigger, true), kPop);
  }
  pulling_ = false;
  if (committed) {
    values_[Scale].to(0.86F, kCommit);
    values_[Alpha].to(0, kCommit);
  } else {
    // Back into the edge, its arrow closing.
    Shape gone = shape(0, false);
    gone.margin = 0;
    gone.arrowHeight = 0;
    aim(gone, kLeave);
    values_[Armed].to(0, kColor);
    values_[Alpha].to(0, kLeave);
  }
  changed();
}

void BackPanel::hide() {
  pulling_ = shown_ = false;
  if (layer_) {
    layer_->setVisible(false);
  }
}

void BackPanel::frame(std::chrono::steady_clock::time_point now) {
  bool moving = false;
  for (foundation::Animator& value : values_) {
    moving = value.advance(now) || moving;
  }
  if (!moving && !pulling_) {
    hide();
    return;
  }
  place();
  changed();
}

void BackPanel::place() {
  if (!layer_) {
    return;
  }
  // The layer travels with the pill, which is drawn in its middle.
  layer_->setBounds(SkIRect::MakeXYWH(
      fromLeft_ ? 0 : screen_.width() - kExtent,
      static_cast<int>(std::lround(values_[Y].value())) - kExtent / 2, kExtent, kExtent));
}

void BackPanel::changed() {
  if (!layer_ || !shown_) {
    return;
  }
  layer_->damage(SkIRect::MakeWH(kExtent, kExtent));
  for (const foundation::Animator& value : values_) {
    if (value.running()) {
      layer_->requestFrame();
      return;
    }
  }
}

void BackPanel::paint(SkCanvas& canvas) {
  const float alpha = std::clamp(values_[Alpha].value(), 0.0F, 1.0F);
  const float width = values_[Width].value();
  if (!shown_ || alpha <= 0 || width <= 0.5F) {
    return;
  }
  canvas.save();
  if (!fromLeft_) {
    canvas.translate(kExtent, 0);
    canvas.scale(-1, 1);
  }
  const float margin = std::max(values_[Margin].value(), 0.0F);
  const float height = std::max(values_[Height].value(), 0.0F);
  const SkRect pill = SkRect::MakeXYWH(margin, (kExtent - height) / 2, width, height);
  canvas.translate(pill.centerX(), pill.centerY());
  canvas.scale(values_[Scale].value(), values_[Scale].value());
  canvas.translate(-pill.centerX(), -pill.centerY());

  const float edge = std::max(values_[EdgeCorner].value(), 0.0F);
  const float away = std::max(values_[FarCorner].value(), 0.0F);
  const SkVector radii[4] = {{edge, edge}, {away, away}, {away, away}, {edge, edge}};
  SkRRect body;
  body.setRectRadii(pill, radii);
  const float armed = std::clamp(values_[Armed].value(), 0.0F, 1.0F);
  const SkColor foreground = mix(colors_.onSurface, colors_.onAccent, armed);

  // A shadow and a hairline set it off from content of its own colour.
  SkPaint shadow;
  shadow.setAntiAlias(true);
  shadow.setColor(SK_ColorBLACK);
  shadow.setAlphaf(0.3F * alpha);
  shadow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, kShadowBlur));
  canvas.save();
  canvas.translate(0, kShadowDrop);
  canvas.drawRRect(body, shadow);
  canvas.restore();

  SkPaint fill;
  fill.setAntiAlias(true);
  fill.setColor(mix(colors_.surface, colors_.accent, armed));
  fill.setAlphaf(fill.getAlphaf() * alpha);
  canvas.drawRRect(body, fill);
  SkPaint line;
  line.setAntiAlias(true);
  line.setStyle(SkPaint::kStroke_Style);
  line.setStrokeWidth(1);
  line.setColor(foreground);
  line.setAlphaf(0.14F * alpha);
  canvas.drawRRect(body, line);

  const float arrowAlpha = std::clamp(values_[ArrowAlpha].value(), 0.0F, 1.0F) * alpha;
  if (arrowAlpha > 0) {
    line.setColor(foreground);
    line.setAlphaf(arrowAlpha);
    line.setStrokeWidth(kArrowStroke);
    line.setStrokeCap(SkPaint::kRound_Cap);
    // The chevron points left, the way back, at either edge; at the right one
    // the pill is mirrored, so the chevron is mirrored back.
    const float length = values_[ArrowLength].value() * (fromLeft_ ? 1 : -1);
    const float half = values_[ArrowHeight].value();
    const float tip = pill.centerX() - length / 2;
    const float middle = pill.centerY();
    canvas.drawLine(tip + length, middle - half, tip, middle, line);
    canvas.drawLine(tip, middle, tip + length, middle + half, line);
  }
  canvas.restore();
}

}  // namespace veyrune::graphics
