// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The blur behind the interface's overlay: a copy of what lies below it, made at
// a quarter of the display's resolution and blurred there, drawn right under the
// overlay. The copy is made again only when what lies below changes, and blurred
// again only when that or the strength does. Internal to the compositor.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

#include "Graphics/Content.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::graphics {

class SceneLayer;

class BackdropBlur final : public Content {
 public:
  struct Source {
    // Draws what lies below, in logical output coordinates.
    std::function<void(SkCanvas&)> draw;
    // Differs whenever draw() may draw something else.
    std::function<std::uint64_t()> state;
    // Draws into an image of this size that lives on the graphics device.
    std::function<sk_sp<SkImage>(SkISize, const std::function<void(SkCanvas&)>&)> snapshot;
  };

  explicit BackdropBlur(Source source) : source_(std::move(source)) {}

  void attach(SceneLayer& layer) { layer_ = &layer; }
  void setOutputScale(float scale) { scale_ = scale; }
  // From 0, sharp, to 1; shown says whether there is an overlay to blur behind.
  void update(float strength, bool shown);
  // The cached images were on a GPU that was reset.
  void forget();

  void resize(SkISize size) override;
  void frame(std::chrono::steady_clock::time_point) override {}
  void paint(SkCanvas& canvas) override;

 private:
  // Brings the blurred copy up to date; outside any painting.
  void compose();

  Source source_;
  SceneLayer* layer_ = nullptr;
  SkISize size_ = SkISize::MakeEmpty();
  float scale_ = 1;
  float strength_ = 0;
  sk_sp<SkImage> below_;
  sk_sp<SkImage> blurred_;
  std::uint64_t state_ = 0;
  float blurredAt_ = -1;  // the strength of blurred_
};

}  // namespace veyrune::graphics
