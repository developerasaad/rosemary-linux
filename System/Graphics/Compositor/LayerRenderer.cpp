// Copyright (c) 2026 Asaad Khan
// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause
//
// The Skia setup is adapted from cutefish-toolkit's src/gpu/egl_context.cpp.
#include "Graphics/Compositor/LayerRenderer.h"

#include <GLES3/gl3.h>
#include <glib.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Graphics/Compositor/Wlroots.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkGraphics.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrContextOptions.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/gpu/ganesh/gl/egl/GrGLMakeEGLInterface.h"

namespace veyrune::graphics {
namespace {

constexpr std::size_t kGlyphCacheBytes = 8 * 1024 * 1024;
constexpr std::size_t kImageCacheBytes = 32 * 1024 * 1024;
constexpr std::size_t kGlyphAtlasBytes = 8 * 1024 * 1024;
constexpr std::size_t kGpuCacheBytes = 64 * 1024 * 1024;

// Makes wlroots' context current and restores what was current before.
class Current {
 public:
  Current(EGLDisplay display, EGLContext context)
      : display_(display),
        previousContext_(eglGetCurrentContext()),
        previousDraw_(eglGetCurrentSurface(EGL_DRAW)),
        previousRead_(eglGetCurrentSurface(EGL_READ)),
        ok_(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context) == EGL_TRUE) {}
  Current(const Current&) = delete;
  Current& operator=(const Current&) = delete;
  ~Current() { eglMakeCurrent(display_, previousDraw_, previousRead_, previousContext_); }
  explicit operator bool() const { return ok_; }

 private:
  EGLDisplay display_;
  EGLContext previousContext_;
  EGLSurface previousDraw_;
  EGLSurface previousRead_;
  bool ok_;
};

// wlroots draws from client memory and expects nothing else to be bound.
void restoreDefaults() {
  glBindVertexArray(0);
  // Skia draws instances with the default vertex array. A divisor that it leaves
  // there collapses wlroots' triangles, so parts of the screen are not composed.
  GLint attributes = 0;
  glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &attributes);
  for (GLuint i = 0; i < static_cast<GLuint>(attributes); ++i) {
    glDisableVertexAttribArray(i);
    glVertexAttribDivisor(i, 0);
  }
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glUseProgram(0);
  glActiveTexture(GL_TEXTURE0);
  glBindSampler(0, 0);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_STENCIL_TEST);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

class GlRenderer final : public LayerRenderer {
 public:
  GlRenderer(wlr_renderer* renderer, wlr_allocator* allocator)
      : renderer_(renderer),
        allocator_(allocator),
        display_(wlr_egl_get_display(wlr_gles2_renderer_get_egl(renderer))),
        context_(wlr_egl_get_context(wlr_gles2_renderer_get_egl(renderer))) {}

  ~GlRenderer() override {
    const Current current(display_, context_);
    skia_.reset();
  }

  foundation::Result<void> initialize() {
    const Current current(display_, context_);
    if (!current) {
      return foundation::Error{"egl", "cannot make the renderer's context current"};
    }
    GrContextOptions options;
    options.fGlyphCacheTextureMaximumBytes = kGlyphAtlasBytes;
    skia_ = GrDirectContexts::MakeGL(GrGLInterfaces::MakeEGL(), options);
    if (!skia_) {
      return foundation::Error{"skia", "cannot use the OpenGL ES context"};
    }
    skia_->setResourceCacheLimit(kGpuCacheBytes);
    g_message("rendering with %s", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    restoreDefaults();
    return {};
  }

  std::unique_ptr<LayerBuffers> createBuffers() override;

  void abandon() override {
    if (skia_) {
      skia_->abandonContext();
    }
  }

  sk_sp<SkImage> image(wlr_texture* texture) override {
    wlr_gles2_texture_attribs attributes{};
    wlr_gles2_texture_get_attribs(texture, &attributes);
    GrGLTextureInfo info;
    info.fTarget = attributes.target;
    info.fID = attributes.tex;
    info.fFormat = GL_RGBA8;
    const GrBackendTexture backend =
        GrBackendTextures::MakeGL(static_cast<int>(texture->width),
                                  static_cast<int>(texture->height), skgpu::Mipmapped::kNo, info);
    return SkImages::BorrowTextureFrom(
        skia_.get(), backend, kTopLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType,
        attributes.has_alpha ? kPremul_SkAlphaType : kOpaque_SkAlphaType, nullptr);
  }

  bool read(const SkPixmap& into, const std::function<void(SkCanvas&)>& content) override {
    const Current current(display_, context_);
    if (!current) {
      return false;
    }
    skia_->resetContext();
    const sk_sp<SkSurface> surface =
        SkSurfaces::RenderTarget(skia_.get(), skgpu::Budgeted::kYes,
                                 SkImageInfo::Make(into.width(), into.height(),
                                                   kRGBA_8888_SkColorType, kPremul_SkAlphaType));
    bool done = false;
    if (surface) {
      surface->getCanvas()->clear(SK_ColorBLACK);
      content(*surface->getCanvas());
      done = surface->readPixels(into, 0, 0);
    }
    restoreDefaults();
    return done;
  }

  sk_sp<SkImage> snapshot(SkISize pixels, const std::function<void(SkCanvas&)>& content) override {
    const Current current(display_, context_);
    if (!current) {
      return nullptr;
    }
    skia_->resetContext();
    const sk_sp<SkSurface> surface =
        SkSurfaces::RenderTarget(skia_.get(), skgpu::Budgeted::kYes,
                                 SkImageInfo::Make(pixels.width(), pixels.height(),
                                                   kRGBA_8888_SkColorType, kPremul_SkAlphaType));
    sk_sp<SkImage> taken;
    if (surface) {
      surface->getCanvas()->clear(SK_ColorTRANSPARENT);
      content(*surface->getCanvas());
      taken = surface->makeImageSnapshot();
      skia_->flushAndSubmit(surface.get());
      glFlush();
    }
    restoreDefaults();
    return taken;
  }

 private:
  class Buffers final : public LayerBuffers {
   public:
    explicit Buffers(GlRenderer& owner) : owner_(owner) {}
    ~Buffers() override { release(); }

    wlr_buffer* paint(SkISize pixels, const std::function<void(SkCanvas&)>& content) override {
      if (pixels != size_ || !chain_) {
        release();
        std::uint64_t modifier = DRM_FORMAT_MOD_INVALID;
        wlr_drm_format format{};
        format.format = DRM_FORMAT_ARGB8888;
        format.len = 1;
        format.capacity = 1;
        format.modifiers = &modifier;
        chain_ = wlr_swapchain_create(owner_.allocator_, pixels.width(), pixels.height(), &format);
        size_ = pixels;
      }
      if (!chain_) {
        return nullptr;
      }
      int age = 0;
      wlr_buffer* buffer = wlr_swapchain_acquire(chain_, &age);
      if (!buffer) {
        return nullptr;
      }
      // Looking the framebuffer up binds wlroots' context itself.
      const GLuint framebuffer = wlr_gles2_renderer_get_buffer_fbo(owner_.renderer_, buffer);
      const Current current(owner_.display_, owner_.context_);
      if (!current || framebuffer == 0) {
        wlr_buffer_unlock(buffer);
        return nullptr;
      }
      owner_.skia_->resetContext();
      GrGLFramebufferInfo info;
      info.fFBOID = framebuffer;
      info.fFormat = GL_RGBA8;
      const GrBackendRenderTarget target =
          GrBackendRenderTargets::MakeGL(pixels.width(), pixels.height(), 0, 0, info);
      const sk_sp<SkSurface> surface =
          SkSurfaces::WrapBackendRenderTarget(owner_.skia_.get(), target, kTopLeft_GrSurfaceOrigin,
                                              kRGBA_8888_SkColorType, nullptr, nullptr);
      if (!surface) {
        restoreDefaults();
        wlr_buffer_unlock(buffer);
        return nullptr;
      }
      content(*surface->getCanvas());
      owner_.skia_->flushAndSubmit(surface.get());
      // Out of GPU memory: gives up what the cache holds, for the next frame.
      if (owner_.skia_->oomed()) {
        g_warning("compositor: out of graphics memory");
        owner_.skia_->freeGpuResources();
      }
      // The buffer may be scanned out directly; implicit fencing orders that.
      glFlush();
      restoreDefaults();
      return buffer;
    }

   private:
    void release() {
      if (chain_) {
        wlr_swapchain_destroy(chain_);
        chain_ = nullptr;
      }
    }

    GlRenderer& owner_;
    wlr_swapchain* chain_ = nullptr;
    SkISize size_ = SkISize::MakeEmpty();
  };

  wlr_renderer* renderer_;
  wlr_allocator* allocator_;
  EGLDisplay display_;
  EGLContext context_;
  sk_sp<GrDirectContext> skia_;
};

std::unique_ptr<LayerBuffers> GlRenderer::createBuffers() {
  return std::make_unique<Buffers>(*this);
}

// A buffer in memory that the pixman renderer reads.
struct MemoryBuffer {
  wlr_buffer base{};
  std::vector<std::uint32_t> pixels;
  std::size_t stride = 0;
};
static_assert(offsetof(MemoryBuffer, base) == 0);

MemoryBuffer* fromBase(wlr_buffer* buffer) { return reinterpret_cast<MemoryBuffer*>(buffer); }

const wlr_buffer_impl kMemoryBuffer = {
    .destroy = [](wlr_buffer* buffer) { delete fromBase(buffer); },
    .get_dmabuf = nullptr,
    .get_shm = nullptr,
    .begin_data_ptr_access =
        [](wlr_buffer* buffer, std::uint32_t, void** data, std::uint32_t* format,
           std::size_t* stride) {
          *data = fromBase(buffer)->pixels.data();
          *format = DRM_FORMAT_ARGB8888;
          *stride = fromBase(buffer)->stride;
          return true;
        },
    .end_data_ptr_access = [](wlr_buffer*) {},
};

class SoftwareRenderer final : public LayerRenderer {
 public:
  // Only for tests, which may read the pixels back.
  sk_sp<SkImage> image(wlr_texture* texture) override {
    SkBitmap pixels;
    if (!pixels.tryAllocPixels(SkImageInfo::Make(static_cast<int>(texture->width),
                                                 static_cast<int>(texture->height),
                                                 kBGRA_8888_SkColorType, kPremul_SkAlphaType))) {
      return nullptr;
    }
    const wlr_texture_read_pixels_options options = {
        .data = pixels.getPixels(),
        .format = DRM_FORMAT_ARGB8888,
        .stride = static_cast<std::uint32_t>(pixels.rowBytes()),
        .dst_x = 0,
        .dst_y = 0,
        .src_box = {},
    };
    if (!wlr_texture_read_pixels(texture, &options)) {
      return nullptr;
    }
    pixels.setImmutable();
    return pixels.asImage();
  }

  bool read(const SkPixmap& into, const std::function<void(SkCanvas&)>& content) override {
    const sk_sp<SkSurface> surface =
        SkSurfaces::Raster(SkImageInfo::MakeN32Premul(into.width(), into.height()));
    if (!surface) {
      return false;
    }
    surface->getCanvas()->clear(SK_ColorBLACK);
    content(*surface->getCanvas());
    return surface->readPixels(into, 0, 0);
  }

  sk_sp<SkImage> snapshot(SkISize pixels, const std::function<void(SkCanvas&)>& content) override {
    const sk_sp<SkSurface> surface =
        SkSurfaces::Raster(SkImageInfo::MakeN32Premul(pixels.width(), pixels.height()));
    if (!surface) {
      return nullptr;
    }
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);
    content(*surface->getCanvas());
    return surface->makeImageSnapshot();
  }

  std::unique_ptr<LayerBuffers> createBuffers() override {
    class Buffers final : public LayerBuffers {
     public:
      wlr_buffer* paint(SkISize pixels, const std::function<void(SkCanvas&)>& content) override {
        auto* buffer = new MemoryBuffer;
        buffer->pixels.resize(static_cast<std::size_t>(pixels.width()) *
                              static_cast<std::size_t>(pixels.height()));
        buffer->stride = static_cast<std::size_t>(pixels.width()) * 4;
        wlr_buffer_init(&buffer->base, &kMemoryBuffer, pixels.width(), pixels.height());
        const sk_sp<SkSurface> surface =
            SkSurfaces::WrapPixels(SkImageInfo::Make(pixels.width(), pixels.height(),
                                                     kBGRA_8888_SkColorType, kPremul_SkAlphaType),
                                   buffer->pixels.data(), buffer->stride);
        if (surface) {
          content(*surface->getCanvas());
        }
        // Locked for the caller; destroyed once the last lock is gone.
        wlr_buffer_lock(&buffer->base);
        wlr_buffer_drop(&buffer->base);
        return &buffer->base;
      }
    };
    return std::make_unique<Buffers>();
  }
};

}  // namespace

foundation::Result<std::unique_ptr<LayerRenderer>> createLayerRenderer(wlr_renderer* renderer,
                                                                       wlr_allocator* allocator) {
  SkGraphics::SetFontCacheLimit(kGlyphCacheBytes);
  SkGraphics::SetResourceCacheTotalByteLimit(kImageCacheBytes);
  if (!wlr_renderer_is_gles2(renderer)) {
    g_message("rendering in software");
    return std::unique_ptr<LayerRenderer>(std::make_unique<SoftwareRenderer>());
  }
  auto gl = std::make_unique<GlRenderer>(renderer, allocator);
  if (auto ready = gl->initialize(); !ready) {
    return ready.error();
  }
  return std::unique_ptr<LayerRenderer>(std::move(gl));
}

}  // namespace veyrune::graphics
