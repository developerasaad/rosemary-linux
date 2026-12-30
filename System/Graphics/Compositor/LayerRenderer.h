// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Internal to the compositor: Skia painting into the buffers of the scene graph.
#pragma once

#include <functional>
#include <memory>

#include "Foundation/Result.h"
#include "include/core/SkSize.h"

class SkCanvas;
struct wlr_allocator;
struct wlr_buffer;
struct wlr_renderer;
struct wlr_swapchain;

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
};

// Skia on the OpenGL ES context of wlroots' renderer, or its software rasteriser
// with wlroots' pixman renderer, which tests use.
foundation::Result<std::unique_ptr<LayerRenderer>> createLayerRenderer(wlr_renderer* renderer,
                                                                       wlr_allocator* allocator);

}  // namespace veyrune::graphics
