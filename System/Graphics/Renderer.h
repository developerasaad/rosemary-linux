// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Internal to Graphics: how the pixels of a surface are produced.
#pragma once

#include <wayland-client.h>

#include <memory>

#include "Foundation/Result.h"
#include "include/core/SkRegion.h"
#include "include/core/SkSize.h"

class SkSurface;

namespace veyrune::graphics {

// The buffer to paint next.
struct Buffer {
  SkSurface* surface = nullptr;  // null while every buffer is still in use
  int age = 0;                   // frames since its content was shown, 0 if unknown
};

// The buffers of one Wayland surface.
class RenderTarget {
 public:
  virtual ~RenderTarget() = default;
  virtual void resize(SkISize pixels) = 0;
  virtual foundation::Result<Buffer> begin() = 0;
  // Commits the painted buffer. The damage is what differs from the last frame.
  virtual foundation::Result<void> present(const SkRegion& damage) = 0;
};

class Renderer {
 public:
  virtual ~Renderer() = default;
  virtual foundation::Result<std::unique_ptr<RenderTarget>> createTarget(wl_surface* surface,
                                                                         SkISize pixels) = 0;
};

// Skia on OpenGL ES through EGL.
foundation::Result<std::unique_ptr<Renderer>> createEglRenderer(wl_display* display);
// Skia's software rasteriser into shared memory, for diagnosis.
std::unique_ptr<Renderer> createShmRenderer(wl_shm* shm);

}  // namespace veyrune::graphics
