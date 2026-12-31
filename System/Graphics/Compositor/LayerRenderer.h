// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Internal to the compositor: Skia painting into the buffers of the scene graph.
#pragma once

#include <functional>
#include <memory>

#include "Foundation/Result.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSize.h"

class SkCanvas;
class SkPixmap;
struct wlr_allocator;
struct wlr_buffer;
struct wlr_renderer;
struct wlr_swapchain;
struct wlr_texture;

namespace veyrune::graphics {

// The buffers of one layer.
class LayerBuffers {
 public:
  virtual ~LayerBuffers() = default;
  // Paints a whole buffer of this size and returns it locked: the caller unlocks
  // it. Null when no buffer is available.
  virtual wlr_buffer* paint(SkISize pixels, const std::function<void(SkCanvas&)>& content) = 0;
};

class LayerRenderer {
 public:
  virtual ~LayerRenderer() = default;
  virtual std::unique_ptr<LayerBuffers> createBuffers() = 0;
  // The GPU was reset: forgets every GPU object without touching the context.
  virtual void abandon() {}
  // A client's texture as an image, to draw within the paint() in progress only.
  virtual sk_sp<SkImage> image(wlr_texture* texture) = 0;
  // Draws over black into an image the size of into, and reads it back. Waits
  // for the graphics device: for small images, now and then.
  virtual bool read(const SkPixmap& into, const std::function<void(SkCanvas&)>& content) = 0;
  // Draws into a new image that keeps its contents.
  virtual sk_sp<SkImage> snapshot(SkISize pixels,
                                  const std::function<void(SkCanvas&)>& content) = 0;
};

// Skia on the OpenGL ES context of wlroots' renderer, or its software rasteriser
// with wlroots' pixman renderer, which tests use.
foundation::Result<std::unique_ptr<LayerRenderer>> createLayerRenderer(wlr_renderer* renderer,
                                                                       wlr_allocator* allocator);

}  // namespace veyrune::graphics
