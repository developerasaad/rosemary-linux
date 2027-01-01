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
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkShader.h"

namespace veyrune::graphics {
namespace {

// A blur of at least this many pixels of the quarter copy hides that it is one.
constexpr float kQuarterSigma = 3.0F;
// Below this blur, in pixels of the display, the copy fades in over the sharp
// picture: narrower than this, its halved resolution would show.
constexpr float kFadeSigma = 4.0F;

const SkSamplingOptions kLinear(SkFilterMode::kLinear, SkMipmapMode::kNone);

// Draws an image scaled exactly by scale, its edge pixels repeated beyond it.
void drawScaled(SkCanvas& canvas, const sk_sp<SkImage>& image, float scale, SkPaint paint) {
  paint.setShader(image->makeShader(SkTileMode::kClamp, SkTileMode::kClamp, kLinear,
                                    SkMatrix::Scale(scale, scale)));
  canvas.drawPaint(paint);
}

}  // namespace

float BackdropBlur::sigma() const { return strength_ * kStrongestBlurSigma * scale_; }

void BackdropBlur::update(float strength, bool shown) {
  const float wanted = shown ? std::clamp(strength, 0.0F, 1.0F) : 0.0F;
  const bool changed = wanted != strength_;
  strength_ = wanted;
  if (!layer_) {
    return;
  }
  const bool visible = sigma() >= kLeastBlur;
  layer_->setVisible(visible);
  if (!visible) {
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
  half_.reset();
  quarter_.reset();
  blurred_.reset();
  blurredAt_ = -1;
}

void BackdropBlur::resize(SkISize size) {
  size_ = size;
  forget();
}

void BackdropBlur::compose() {
  // The display's own pixels, halved; the logical size may round up past them.
  const SkISize pixels = {
      static_cast<int>(std::lround(static_cast<float>(size_.width()) * scale_ / 2)),
      static_cast<int>(std::lround(static_cast<float>(size_.height()) * scale_ / 2))};
  if (pixels.isEmpty()) {
    return;
  }
  const std::uint64_t state = source_.state();
  if (!half_ || state != state_) {
    // Drawn at half the display's scale, each pixel of a client's buffer pairs
    // is sampled between them, which averages them.
    half_ = source_.snapshot(pixels, [&](SkCanvas& canvas) {
      canvas.clear(SK_ColorBLACK);
      canvas.scale(scale_ / 2, scale_ / 2);
      source_.draw(canvas);
    });
    quarter_.reset();
    state_ = state;
    blurredAt_ = -1;
  }
  if (!half_ || strength_ == blurredAt_) {
    return;
  }

  sk_sp<SkImage> from = half_;
  reduction_ = 2;
  if (sigma() >= kQuarterSigma * 4) {
    if (!quarter_) {
      const SkISize quarter = {(pixels.width() + 1) / 2, (pixels.height() + 1) / 2};
      quarter_ = source_.snapshot(
          quarter, [&](SkCanvas& canvas) { drawScaled(canvas, half_, 0.5F, SkPaint()); });
    }
    if (quarter_) {
      from = quarter_;
      reduction_ = 4;
    }
  }
  const SkRect bounds = SkRect::Make(from->dimensions());
  blurred_ = source_.snapshot(from->dimensions(), [&](SkCanvas& canvas) {
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kSrc);
    paint.setImageFilter(backdropFilter(sigma() / reduction_, bounds));
    canvas.drawImage(from, 0, 0, kLinear, &paint);
  });
  blurredAt_ = strength_;
}

void BackdropBlur::paint(SkCanvas& canvas) {
  if (!blurred_ || sigma() < kLeastBlur) {
    return;
  }
  SkPaint paint;
  paint.setAlphaf(std::min(sigma() / kFadeSigma, 1.0F));
  // The layer is painted in logical coordinates; one pixel of the copy is
  // reduction_ pixels of the display.
  drawScaled(canvas, blurred_, reduction_ / scale_, std::move(paint));
}

}  // namespace veyrune::graphics
