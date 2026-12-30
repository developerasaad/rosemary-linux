// Copyright (c) 2026 Asaad Khan
// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause
//
// EGL setup, buffer age and damage swaps adapted from cutefish-toolkit's
// src/gpu/egl_context.cpp.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <glib.h>
#include <wayland-egl.h>

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Handle.h"
#include "Graphics/Renderer.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/gpu/ganesh/gl/egl/GrGLMakeEGLInterface.h"

namespace veyrune::graphics {
namespace {

// The Skia GPU resource cache is bounded to this many bytes.
constexpr std::size_t kResourceCacheBytes = 64 * 1024 * 1024;

foundation::Error eglError(const char* what) {
  const foundation::GCharPtr message(
      g_strdup_printf("%s (EGL error 0x%x)", what, static_cast<unsigned>(eglGetError())));
  return {"egl", message.get()};
}

class EglRenderer final : public Renderer {
 public:
  EglRenderer() = default;
  ~EglRenderer() override;

  foundation::Result<void> initialize(wl_display* display);
  foundation::Result<std::unique_ptr<RenderTarget>> createTarget(wl_surface* surface,
                                                                 SkISize pixels) override;

  bool makeCurrent(EGLSurface surface) const {
    return eglMakeCurrent(display_, surface, surface, context_) == EGL_TRUE;
  }
  EGLDisplay display() const { return display_; }
  GrDirectContext* skia() const { return skia_.get(); }
  int stencilBits() const { return stencilBits_; }
  bool hasBufferAge() const { return hasBufferAge_; }
  PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swapWithDamage() const { return swapWithDamage_; }

 private:
  EGLDisplay display_ = EGL_NO_DISPLAY;
  EGLConfig config_ = nullptr;
  EGLContext context_ = EGL_NO_CONTEXT;
  EGLint stencilBits_ = 0;
  bool hasBufferAge_ = false;
  PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swapWithDamage_ = nullptr;
  sk_sp<GrDirectContext> skia_;
};

class EglTarget final : public RenderTarget {
 public:
  using Window = foundation::Handle<wl_egl_window, wl_egl_window_destroy>;

  EglTarget(EglRenderer& renderer, Window window, EGLSurface surface, SkISize pixels)
      : renderer_(renderer), window_(std::move(window)), surface_(surface), pixels_(pixels) {}
  ~EglTarget() override {
    // Skia releases its objects with the context current.
    renderer_.makeCurrent(EGL_NO_SURFACE);
    skSurface_.reset();
    eglDestroySurface(renderer_.display(), surface_);
  }

  void resize(SkISize pixels) override {
    pixels_ = pixels;
    skSurface_.reset();
    wl_egl_window_resize(window_.get(), pixels.width(), pixels.height(), 0, 0);
  }

  foundation::Result<Buffer> begin() override {
    if (!renderer_.makeCurrent(surface_)) {
      return eglError("cannot make the surface current");
    }
    EGLint age = 0;
    if (renderer_.hasBufferAge() &&
        !eglQuerySurface(renderer_.display(), surface_, EGL_BUFFER_AGE_EXT, &age)) {
      age = 0;
    }
    if (!skSurface_) {
      GrGLFramebufferInfo framebuffer;
      framebuffer.fFBOID = 0;
      framebuffer.fFormat = GL_RGBA8;
      const GrBackendRenderTarget target = GrBackendRenderTargets::MakeGL(
          pixels_.width(), pixels_.height(), 0, renderer_.stencilBits(), framebuffer);
      skSurface_ = SkSurfaces::WrapBackendRenderTarget(renderer_.skia(), target,
                                                       kBottomLeft_GrSurfaceOrigin,
                                                       kRGBA_8888_SkColorType, nullptr, nullptr);
      if (!skSurface_) {
        return foundation::Error{"skia", "cannot wrap the EGL surface"};
      }
    }
    return Buffer{skSurface_.get(), age};
  }

  foundation::Result<void> present(const SkRegion& damage) override {
    renderer_.skia()->flushAndSubmit(skSurface_.get());
    if (renderer_.skia()->abandoned() || renderer_.skia()->isDeviceLost()) {
      return foundation::Error{"skia", "the GPU context was lost"};
    }
    EGLBoolean swapped = EGL_FALSE;
    if (renderer_.swapWithDamage()) {
      // EGL counts rows from the bottom.
      std::vector<EGLint> rects;
      for (SkRegion::Iterator it(damage); !it.done(); it.next()) {
        const SkIRect& rect = it.rect();
        rects.insert(rects.end(), {rect.left(), pixels_.height() - rect.bottom(), rect.width(),
                                   rect.height()});
      }
      swapped = renderer_.swapWithDamage()(renderer_.display(), surface_, rects.data(),
                                           static_cast<EGLint>(rects.size() / 4));
    } else {
      swapped = eglSwapBuffers(renderer_.display(), surface_);
    }
    if (!swapped) {
      return eglError("cannot swap buffers");
    }
    return {};
  }

 private:
  EglRenderer& renderer_;
  Window window_;
  EGLSurface surface_;
  SkISize pixels_;
  sk_sp<SkSurface> skSurface_;
};

EglRenderer::~EglRenderer() {
  if (display_ == EGL_NO_DISPLAY) {
    return;
  }
  if (skia_) {
    makeCurrent(EGL_NO_SURFACE);
    skia_->abandonContext();
    skia_.reset();
  }
  eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  if (context_ != EGL_NO_CONTEXT) {
    eglDestroyContext(display_, context_);
  }
  eglTerminate(display_);
  eglReleaseThread();
}

foundation::Result<void> EglRenderer::initialize(wl_display* display) {
  display_ = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, nullptr);
  if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, nullptr, nullptr)) {
    display_ = EGL_NO_DISPLAY;
    return eglError("cannot initialise EGL on the Wayland display");
  }
  if (!eglBindAPI(EGL_OPENGL_ES_API)) {
    return eglError("OpenGL ES is not available");
  }
  const EGLint attributes[] = {EGL_SURFACE_TYPE,
                               EGL_WINDOW_BIT,
                               EGL_RENDERABLE_TYPE,
                               EGL_OPENGL_ES3_BIT,
                               EGL_RED_SIZE,
                               8,
                               EGL_GREEN_SIZE,
                               8,
                               EGL_BLUE_SIZE,
                               8,
                               EGL_ALPHA_SIZE,
                               8,
                               EGL_STENCIL_SIZE,
                               8,
                               EGL_NONE};
  EGLint count = 0;
  if (!eglChooseConfig(display_, attributes, nullptr, 0, &count) || count == 0) {
    return eglError("no suitable EGL config");
  }
  std::vector<EGLConfig> configs(static_cast<std::size_t>(count));
  eglChooseConfig(display_, attributes, configs.data(), count, &count);
  // Larger formats sort first; take an 8-bit one if there is one.
  config_ = configs.front();
  for (EGLConfig candidate : configs) {
    EGLint red = 0;
    eglGetConfigAttrib(display_, candidate, EGL_RED_SIZE, &red);
    if (red == 8) {
      config_ = candidate;
      break;
    }
  }
  eglGetConfigAttrib(display_, config_, EGL_STENCIL_SIZE, &stencilBits_);

  const char* extensions = eglQueryString(display_, EGL_EXTENSIONS);
  const auto has = [extensions](const char* name) {
    return extensions && std::strstr(extensions, name);
  };
  hasBufferAge_ = has("EGL_EXT_buffer_age");
  if (has("EGL_KHR_swap_buffers_with_damage")) {
    swapWithDamage_ = reinterpret_cast<PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC>(
        eglGetProcAddress("eglSwapBuffersWithDamageKHR"));
  } else if (has("EGL_EXT_swap_buffers_with_damage")) {
    swapWithDamage_ = reinterpret_cast<PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC>(
        eglGetProcAddress("eglSwapBuffersWithDamageEXT"));
  }

  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, version);
  if (context_ == EGL_NO_CONTEXT) {
    return eglError("cannot create an OpenGL ES 3 context");
  }
  // Skia probes the driver with the context current, before any window exists.
  if (!makeCurrent(EGL_NO_SURFACE)) {
    return eglError("cannot make the context current without a surface");
  }
  skia_ = GrDirectContexts::MakeGL(GrGLInterfaces::MakeEGL());
  if (!skia_) {
    return foundation::Error{"skia", "cannot use the OpenGL ES context"};
  }
  skia_->setResourceCacheLimit(kResourceCacheBytes);
  g_message("rendering with %s, buffer age %s, swap with damage %s",
            reinterpret_cast<const char*>(glGetString(GL_RENDERER)), hasBufferAge_ ? "yes" : "no",
            swapWithDamage_ ? "yes" : "no");
  return {};
}

foundation::Result<std::unique_ptr<RenderTarget>> EglRenderer::createTarget(wl_surface* surface,
                                                                            SkISize pixels) {
  EglTarget::Window window(wl_egl_window_create(surface, pixels.width(), pixels.height()));
  if (!window) {
    return foundation::Error{"egl", "cannot create a Wayland EGL window"};
  }
  EGLSurface eglSurface =
      eglCreatePlatformWindowSurface(display_, config_, window.get(), nullptr);
  if (eglSurface == EGL_NO_SURFACE) {
    return eglError("cannot create a window surface");
  }
  // Frame callbacks pace drawing; a swap must never wait for one.
  if (!makeCurrent(eglSurface) || !eglSwapInterval(display_, 0)) {
    const foundation::Error error = eglError("cannot set up the window surface");
    eglDestroySurface(display_, eglSurface);
    return error;
  }
  return std::unique_ptr<RenderTarget>(
      std::make_unique<EglTarget>(*this, std::move(window), eglSurface, pixels));
}

}  // namespace

foundation::Result<std::unique_ptr<Renderer>> createEglRenderer(wl_display* display) {
  auto renderer = std::make_unique<EglRenderer>();
  if (auto ready = renderer->initialize(display); !ready) {
    return ready.error();
  }
  return std::unique_ptr<Renderer>(std::move(renderer));
}

}  // namespace veyrune::graphics
