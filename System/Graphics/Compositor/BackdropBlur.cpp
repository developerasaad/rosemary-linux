// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Graphics/Compositor/BackdropBlur.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Graphics/Backdrop.h"
#include "Graphics/Compositor/Server.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"

namespace veyrune::graphics {
namespace {

// The copy has this share of the display's resolution in each direction.
constexpr float kResolution = 0.25F;
// Below this strength a light blur fades in over the sharp picture, as the copy's
// low resolution would show through less of a blur.
constexpr float kFadeIn = 0.25F;

}  // namespace

void BackdropBlur::update(float strength, bool shown) {
  const float wanted = shown ? std::clamp(strength, 0.0F, 1.0F) : 0.0F;
  const bool changed = wanted != strength_;
  strength_ = wanted;
  if (!layer_) {
    return;
  }
  layer_->setVisible(wanted > 0);
  if (wanted <= 0) {
    // Nothing is kept of what was behind.
    if (changed) {
      layer_->release();
    }
    forget();
    return;
  }
  const float blurredAt = blurredAt_;
  const std::uint64_t state = state_;
  compose();
  if (changed || blurredAt != blurredAt_ || state != state_) {
    layer_->damage(SkIRect::MakeSize(size_));
  }
}

void BackdropBlur::forget() {
  below_.reset();
  blurred_.reset();
  blurredAt_ = -1;
}

void BackdropBlur::resize(SkISize size) {
  size_ = size;
  forget();
}

void BackdropBlur::compose() {
  const float perLogical = scale_ * kResolution;
  const SkISize pixels = {
      static_cast<int>(std::ceil(static_cast<float>(size_.width()) * perLogical)),
      static_cast<int>(std::ceil(static_cast<float>(size_.height()) * perLogical))};
  if (pixels.isEmpty()) {
    return;
  }

  const std::uint64_t state = source_.state();
  if (!below_ || state != state_) {
    below_ = source_.snapshot(pixels, [&](SkCanvas& canvas) {
      canvas.clear(SK_ColorBLACK);
      canvas.scale(perLogical, perLogical);
      source_.draw(canvas);
    });
    state_ = state;
    blurredAt_ = -1;
  }

  // A blur narrower than the fade's would show the copy's low resolution.
  const float radius = std::max(strength_, kFadeIn);
  if (!below_ || radius == blurredAt_) {
    return;
  }
  blurred_ = source_.snapshot(pixels, [&](SkCanvas& canvas) {
    canvas.drawImage(below_, 0, 0);
    // The filter works in the canvas's own units, so that scaled it matches the
    // blur the interface draws within its surfaces.
    canvas.scale(perLogical, perLogical);
    SkPaint replace;
    replace.setBlendMode(SkBlendMode::kSrc);
    const sk_sp<SkImageFilter> filter = backdropFilter(radius);
    const SkRect bounds = SkRect::Make(size_);
    canvas.saveLayer(SkCanvas::SaveLayerRec(&bounds, &replace, filter.get(), 0));
    canvas.restore();
  });
  blurredAt_ = radius;
}

void BackdropBlur::paint(SkCanvas& canvas) {
  if (!blurred_ || strength_ <= 0) {
    return;
  }
  SkPaint paint;
  paint.setAlphaf(std::min(strength_ / kFadeIn, 1.0F));
  canvas.drawImageRect(
      blurred_,
      SkRect::MakeWH(static_cast<float>(blurred_->width()), static_cast<float>(blurred_->height())),
      SkRect::MakeWH(static_cast<float>(blurred_->width()) / (scale_ * kResolution),
                     static_cast<float>(blurred_->height()) / (scale_ * kResolution)),
      SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kNone), &paint,
      SkCanvas::kStrict_SrcRectConstraint);
}

}  // namespace veyrune::graphics
