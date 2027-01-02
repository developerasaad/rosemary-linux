// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Surface.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "Interface/Toolkit/DisplayImpl.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/gpu/ganesh/gl/egl/GrGLMakeEGLInterface.h"

namespace veyrune::toolkit {

namespace {

constexpr unsigned kRgba8 = 0x8058;

Surface::Impl* self(void* data) { return static_cast<Surface::Impl*>(data); }

const xdg_surface_listener kShellSurface = {
    .configure =
        [](void* data, xdg_surface* acknowledged, std::uint32_t serial) {
          xdg_surface_ack_configure(acknowledged, serial);
          Surface::Impl* impl = self(data);
          if (!impl->pending.isEmpty()) {
            impl->size = impl->pending;
          }
          const Insets& next = impl->pendingInsets;
          if (next.left != impl->insets.left || next.top != impl->insets.top ||
              next.right != impl->insets.right || next.bottom != impl->insets.bottom) {
            impl->insets = next;
            impl->scene->setSafeInsets(next);
            if (impl->insetsChanged) {
              impl->insetsChanged(impl->insets);
            }
          }
          impl->configured();
        },
};

const xdg_toplevel_listener kToplevel = {
    .configure = [](void* data, xdg_toplevel*, std::int32_t width, std::int32_t height,
                    wl_array*) { self(data)->pending = SkISize::Make(width, height); },
    .close =
        [](void* data, xdg_toplevel*) {
          Surface::Impl* impl = self(data);
          if (impl->closed) {
            const auto closed = impl->closed;
            closed();
          }
        },
    .configure_bounds = [](void*, xdg_toplevel*, std::int32_t, std::int32_t) {},
    .wm_capabilities = [](void*, xdg_toplevel*, wl_array*) {},
};

const veyrune_safe_area_v1_listener kSafeArea = {
    .insets =
        [](void* data, veyrune_safe_area_v1*, std::int32_t top, std::int32_t right,
           std::int32_t bottom, std::int32_t left) {
          self(data)->pendingInsets = {static_cast<float>(left), static_cast<float>(top),
                                       static_cast<float>(right), static_cast<float>(bottom)};
        },
};

const zwlr_layer_surface_v1_listener kLayerSurface = {
    .configure =
        [](void* data, zwlr_layer_surface_v1* acknowledged, std::uint32_t serial,
           std::uint32_t width, std::uint32_t height) {
          zwlr_layer_surface_v1_ack_configure(acknowledged, serial);
          Surface::Impl* impl = self(data);
          impl->size = SkISize::Make(
              width > 0 ? static_cast<int>(width) : std::max(impl->layerOptions.width, 1),
              height > 0 ? static_cast<int>(height) : std::max(impl->layerOptions.height, 1));
          impl->configured();
        },
    .closed =
        [](void* data, zwlr_layer_surface_v1*) {
          Surface::Impl* impl = self(data);
          impl->destroyRole();
          if (impl->closed) {
            const auto closed = impl->closed;
            closed();
          }
        },
};

const ext_session_lock_surface_v1_listener kLockSurface = {
    .configure =
        [](void* data, ext_session_lock_surface_v1* acknowledged, std::uint32_t serial,
           std::uint32_t width, std::uint32_t height) {
          ext_session_lock_surface_v1_ack_configure(acknowledged, serial);
          Surface::Impl* impl = self(data);
          impl->size = SkISize::Make(static_cast<int>(width), static_cast<int>(height));
          impl->configured();
        },
};

const wp_fractional_scale_v1_listener kScale = {
    .preferred_scale =
        [](void* data, wp_fractional_scale_v1*, std::uint32_t in120ths) {
          Surface::Impl* impl = self(data);
          impl->scale = static_cast<float>(in120ths) / 120;
          if (impl->scaled) {
            impl->scaled(impl->scale);
          }
          if (impl->isConfigured) {
            impl->applySize();
          }
        },
};

const wl_callback_listener kFrame = {
    .done =
        [](void* data, wl_callback* callback, std::uint32_t) {
          Surface::Impl* impl = self(data);
          wl_callback_destroy(callback);
          impl->frameCallback = nullptr;
          if (impl->dirty || impl->frameRequested) {
            impl->draw();
          }
        },
};

}  // namespace

struct SessionLock::Listener {
  static void locked(void* data, ext_session_lock_v1*) {
    static_cast<SessionLock*>(data)->confirmed_ = true;
  }
  static void finished(void* data, ext_session_lock_v1*) {
    auto* lock = static_cast<SessionLock*>(data);
    lock->unlock();
    // Copied first: the callback may destroy the lock.
    if (const auto callback = lock->finished_) {
      callback();
    }
  }
  static constexpr ext_session_lock_v1_listener kListener = {.locked = locked,
                                                             .finished = finished};
};

std::unique_ptr<SessionLock> SessionLock::acquire(Display& display,
                                                  std::function<void()> finished) {
  ext_session_lock_manager_v1* manager = display.lockManager();
  if (!manager) {
    return nullptr;
  }
  std::unique_ptr<SessionLock> lock(
      new SessionLock(ext_session_lock_manager_v1_lock(manager), std::move(finished)));
  ext_session_lock_v1_add_listener(lock->handle_, &Listener::kListener, lock.get());
  return lock;
}

SessionLock::SessionLock(ext_session_lock_v1* handle, std::function<void()> finished)
    : handle_(handle), finished_(std::move(finished)) {}

SessionLock::~SessionLock() {
  if (!handle_) {
    return;
  }
  if (confirmed_) {
    // The compositor keeps the session locked: destroying the lock is not allowed.
    wl_proxy_destroy(reinterpret_cast<wl_proxy*>(handle_));
  } else {
    ext_session_lock_v1_destroy(handle_);
  }
}

void SessionLock::unlock() {
  if (!handle_) {
    return;
  }
  if (confirmed_) {
    ext_session_lock_v1_unlock_and_destroy(handle_);
  } else {
    ext_session_lock_v1_destroy(handle_);
  }
  handle_ = nullptr;
}

Surface::Impl::Impl(Display::Impl& owner, Role kind) : display(owner), role(kind) {
  display.surfaces.insert(this);
}

Surface::Impl::~Impl() {
  if (token) {
    xdg_activation_token_v1_destroy(token);
  }
  if (scene) {
    scene->setOutput(nullptr);
  }
  destroyRole();
  display.surfaces.erase(this);
}

bool Surface::Impl::create() {
  surface = wl_compositor_create_surface(display.compositor);
  if (!surface) {
    return false;
  }
  if (display.viewporter && display.scaleManager) {
    viewport = wp_viewporter_get_viewport(display.viewporter, surface);
    fractional = wp_fractional_scale_manager_v1_get_fractional_scale(display.scaleManager, surface);
    wp_fractional_scale_v1_add_listener(fractional, &kScale, this);
  }
  switch (role) {
    case Role::Window:
      if (!display.shell) {
        return false;
      }
      shellSurface = xdg_wm_base_get_xdg_surface(display.shell, surface);
      xdg_surface_add_listener(shellSurface, &kShellSurface, this);
      toplevel = xdg_surface_get_toplevel(shellSurface);
      xdg_toplevel_add_listener(toplevel, &kToplevel, this);
      xdg_toplevel_set_app_id(toplevel, appId.c_str());
      xdg_toplevel_set_title(toplevel, title.c_str());
      // Before the first commit, so that the first configure covers the display.
      if (display.safeAreas) {
        safeArea = veyrune_safe_area_manager_v1_get_safe_area(display.safeAreas, surface);
        veyrune_safe_area_v1_add_listener(safeArea, &kSafeArea, this);
      }
      break;
    case Role::Layer: {
      if (!display.layerShell) {
        return false;
      }
      layerSurface = zwlr_layer_shell_v1_get_layer_surface(
          display.layerShell, surface, nullptr, layerOptions.layer, layerOptions.name.c_str());
      zwlr_layer_surface_v1_add_listener(layerSurface, &kLayerSurface, this);
      zwlr_layer_surface_v1_set_anchor(layerSurface, layerOptions.anchor);
      zwlr_layer_surface_v1_set_size(layerSurface, static_cast<std::uint32_t>(layerOptions.width),
                                     static_cast<std::uint32_t>(layerOptions.height));
      zwlr_layer_surface_v1_set_exclusive_zone(layerSurface, layerOptions.exclusive);
      zwlr_layer_surface_v1_set_margin(layerSurface, 0, 0, layerOptions.marginBottom, 0);
      zwlr_layer_surface_v1_set_keyboard_interactivity(
          layerSurface,
          layerOptions.keyboard   ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
          : layerOptions.onDemand ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND
                                  : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
      break;
    }
    case Role::Lock:
      if (!lock || !display.output) {
        return false;
      }
      lockSurface = ext_session_lock_v1_get_lock_surface(lock, surface, display.output);
      ext_session_lock_surface_v1_add_listener(lockSurface, &kLockSurface, this);
      // A lock surface commits nothing before its first buffer.
      return true;
  }
  applyInputArea();
  wl_surface_commit(surface);
  return true;
}

void Surface::Impl::releaseEgl() {
  if (eglSurface != EGL_NO_SURFACE) {
    display.makeCurrent(EGL_NO_SURFACE);
    eglDestroySurface(display.egl, eglSurface);
    eglSurface = EGL_NO_SURFACE;
  }
  if (native) {
    wl_egl_window_destroy(native);
    native = nullptr;
  }
}

void Surface::Impl::destroyRole() {
  display.forget(*this);
  drawTimer.reset();
  if (frameCallback) {
    wl_callback_destroy(frameCallback);
    frameCallback = nullptr;
  }
  releaseEgl();
  if (toplevel) {
    xdg_toplevel_destroy(toplevel);
    toplevel = nullptr;
  }
  if (shellSurface) {
    xdg_surface_destroy(shellSurface);
    shellSurface = nullptr;
  }
  // After the window, which keeps its place while it closes.
  if (safeArea) {
    veyrune_safe_area_v1_destroy(safeArea);
    safeArea = nullptr;
  }
  if (layerSurface) {
    zwlr_layer_surface_v1_destroy(layerSurface);
    layerSurface = nullptr;
  }
  if (lockSurface) {
    ext_session_lock_surface_v1_destroy(lockSurface);
    lockSurface = nullptr;
  }
  if (fractional) {
    wp_fractional_scale_v1_destroy(fractional);
    fractional = nullptr;
  }
  if (viewport) {
    wp_viewport_destroy(viewport);
    viewport = nullptr;
  }
  if (surface) {
    wl_surface_destroy(surface);
    surface = nullptr;
  }
  isConfigured = false;
  dirty = true;
}

int Surface::Impl::pixels(int logical) const {
  return static_cast<int>(std::lround(static_cast<float>(logical) * scale));
}

void Surface::Impl::configured() {
  isConfigured = true;
  if (!native) {
    native = wl_egl_window_create(surface, pixels(size.width()), pixels(size.height()));
    eglSurface = native
                     ? eglCreatePlatformWindowSurface(display.egl, display.config, native, nullptr)
                     : EGL_NO_SURFACE;
    if (eglSurface == EGL_NO_SURFACE || !display.makeCurrent(eglSurface)) {
      g_critical("window: cannot create the OpenGL ES surface");
      display.loop.quit();
      return;
    }
    // The frame callbacks pace the drawing, so the swap never blocks the loop.
    eglSwapInterval(display.egl, 0);
    if (!display.skia) {
      display.skia = GrDirectContexts::MakeGL(GrGLInterfaces::MakeEGL());
    }
    if (!display.skia) {
      g_critical("window: Skia cannot use the OpenGL ES context");
      display.loop.quit();
      return;
    }
  }
  applySize();
  if (const auto waiting = std::exchange(configuredOnce, nullptr)) {
    waiting();
  }
}

void Surface::Impl::applySize() {
  if (native) {
    wl_egl_window_resize(native, pixels(size.width()), pixels(size.height()), 0, 0);
  }
  if (viewport) {
    wp_viewport_set_destination(viewport, size.width(), size.height());
  }
  scene->resize(size);
  dirty = true;
  schedule();
}

void Surface::Impl::applyInputArea() {
  if (!surface) {
    return;
  }
  if (!inputArea) {
    wl_surface_set_input_region(surface, nullptr);
    return;
  }
  wl_region* region = wl_compositor_create_region(display.compositor);
  for (const SkIRect& rect : *inputArea) {
    wl_region_add(region, rect.x(), rect.y(), rect.width(), rect.height());
  }
  wl_surface_set_input_region(surface, region);
  wl_region_destroy(region);
}

void Surface::Impl::schedule() {
  if (isConfigured && !frameCallback && !drawTimer) {
    drawTimer = display.loop.after(std::chrono::milliseconds(0), [this] {
      drawTimer.reset();
      draw();
    });
  }
}

void Surface::Impl::draw() {
  if (!isConfigured || frameCallback || !display.skia || held) {
    return;
  }
  if (std::exchange(frameRequested, false)) {
    scene->frame(std::chrono::steady_clock::now());
  }
  // An animation may have removed the surface.
  if (!isConfigured) {
    return;
  }
  if (!dirty) {
    // An animation that changed nothing yet has no buffer to wait for.
    if (frameRequested) {
      drawTimer = display.loop.after(std::chrono::milliseconds(16), [this] {
        drawTimer.reset();
        draw();
      });
    }
    return;
  }
  if (!display.makeCurrent(eglSurface)) {
    failed("cannot draw");
    return;
  }
  const int width = pixels(size.width());
  const int height = pixels(size.height());
  display.skia->resetContext();
  GrGLFramebufferInfo info;
  info.fFBOID = 0;
  info.fFormat = kRgba8;
  const GrBackendRenderTarget target = GrBackendRenderTargets::MakeGL(width, height, 0, 8, info);
  const sk_sp<SkSurface> frame =
      SkSurfaces::WrapBackendRenderTarget(display.skia.get(), target, kBottomLeft_GrSurfaceOrigin,
                                          kRGBA_8888_SkColorType, nullptr, nullptr);
  if (!frame) {
    g_warning("window: cannot wrap the frame");
    return;
  }
  dirty = false;
  SkCanvas& canvas = *frame->getCanvas();
  // Layer surfaces are translucent where they paint nothing.
  canvas.clear(role == Role::Window ? SK_ColorBLACK : SK_ColorTRANSPARENT);
  canvas.save();
  canvas.scale(static_cast<float>(width) / static_cast<float>(size.width()),
               static_cast<float>(height) / static_cast<float>(size.height()));
  scene->paint(canvas);
  canvas.restore();
  display.skia->flushAndSubmit(frame.get());

  frameCallback = wl_surface_frame(surface);
  wl_callback_add_listener(frameCallback, &kFrame, this);
  if (!eglSwapBuffers(display.egl, eglSurface)) {
    // Nothing was committed, so the callback would never be done.
    failed("cannot show a frame");
    wl_callback_destroy(frameCallback);
    frameCallback = nullptr;
    dirty = true;
    drawTimer = display.loop.after(std::chrono::milliseconds(100), [this] {
      drawTimer.reset();
      draw();
    });
    return;
  }
  wl_display_flush(display.display);
  if (!drawn) {
    drawn = true;
    if (firstFrame) {
      const auto done = std::exchange(firstFrame, nullptr);
      done();
    }
  }
}

// A client cannot draw with a lost context again: it ends, and the compositor
// starts the interface anew.
void Surface::Impl::failed(const char* what) {
  const EGLint error = eglGetError();
  g_warning("window: %s: EGL error %#x", what, static_cast<unsigned>(error));
  if (error == EGL_CONTEXT_LOST) {
    display.recover();
  }
}

void Surface::Impl::damage(const SkIRect&) {
  dirty = true;
  schedule();
}

void Surface::Impl::requestFrame() {
  frameRequested = true;
  schedule();
}

void Surface::Impl::setTextInput(const std::optional<TextInputState>& state) {
  const bool wanted = state.has_value();
  const bool was = textState.has_value();
  textState = state;
  if (display.textSurface == this) {
    display.sendTextState();
  }
  if (textChanged && (wanted != was || wanted)) {
    const auto changed = textChanged;
    changed();
  }
}

// The public interface.

Surface::Surface(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

Surface::~Surface() = default;

foundation::Result<std::unique_ptr<Surface>> Surface::layer(Display& display, LayerOptions options,
                                                            const Appearance& appearance,
                                                            std::unique_ptr<View> root,
                                                            bool mapped) {
  auto impl = std::make_unique<Impl>(*display.impl_, Impl::Role::Layer);
  impl->layerOptions = std::move(options);
  impl->scene = std::make_unique<Scene>(display.impl_->loop, appearance, std::move(root));
  impl->scene->setOutput(impl.get());
  if (mapped && !impl->create()) {
    return foundation::Error{"window", "cannot create a layer surface"};
  }
  return std::unique_ptr<Surface>(new Surface(std::move(impl)));
}

foundation::Result<std::unique_ptr<Surface>> Surface::window(Display& display,
                                                             const std::string& appId,
                                                             const std::string& title,
                                                             const Appearance& appearance,
                                                             std::unique_ptr<View> root) {
  auto impl = std::make_unique<Impl>(*display.impl_, Impl::Role::Window);
  impl->appId = appId;
  impl->title = title;
  impl->scene = std::make_unique<Scene>(display.impl_->loop, appearance, std::move(root));
  impl->scene->setOutput(impl.get());
  if (!impl->create()) {
    return foundation::Error{"window", "cannot create a window"};
  }
  return std::unique_ptr<Surface>(new Surface(std::move(impl)));
}

foundation::Result<std::unique_ptr<Surface>> Surface::lock(Display& display,
                                                           ext_session_lock_v1* lock,
                                                           const Appearance& appearance,
                                                           std::unique_ptr<View> root) {
  auto impl = std::make_unique<Impl>(*display.impl_, Impl::Role::Lock);
  impl->lock = lock;
  impl->scene = std::make_unique<Scene>(display.impl_->loop, appearance, std::move(root));
  impl->scene->setOutput(impl.get());
  if (!impl->create()) {
    return foundation::Error{"window", "cannot create a lock surface"};
  }
  return std::unique_ptr<Surface>(new Surface(std::move(impl)));
}

Scene& Surface::scene() { return *impl_->scene; }
SkISize Surface::size() const { return impl_->size; }
float Surface::scale() const { return impl_->scale; }
bool Surface::wantsText() const { return impl_->textState.has_value(); }
bool Surface::wantsPassword() const { return impl_->textState && impl_->textState->password; }
void Surface::setOnTextChanged(std::function<void()> callback) {
  impl_->textChanged = std::move(callback);
}
void Surface::setOnClose(std::function<void()> callback) { impl_->closed = std::move(callback); }
void Surface::setOnScale(std::function<void(float)> callback) {
  impl_->scaled = std::move(callback);
  impl_->scaled(impl_->scale);
}
void Surface::setOnInsets(std::function<void(const Insets&)> callback) {
  impl_->insetsChanged = std::move(callback);
  impl_->insetsChanged(impl_->insets);
}

void Surface::whenConfigured(std::function<void()> done) {
  if (impl_->isConfigured) {
    done();
  } else {
    impl_->configuredOnce = std::move(done);
  }
}

void Surface::setOnDrawn(std::function<void()> callback) {
  impl_->firstFrame = std::move(callback);
}

void Surface::setMapped(bool mapped) {
  if (impl_->role != Impl::Role::Layer || mapped == (impl_->surface != nullptr)) {
    return;
  }
  if (mapped) {
    if (!impl_->create()) {
      g_warning("window: cannot map %s", impl_->layerOptions.name.c_str());
    }
  } else {
    impl_->destroyRole();
  }
}

bool Surface::mapped() const { return impl_->surface != nullptr; }

void Surface::update(const LayerOptions& options) {
  impl_->layerOptions = options;
  if (!impl_->layerSurface) {
    return;
  }
  zwlr_layer_surface_v1_set_size(impl_->layerSurface, static_cast<std::uint32_t>(options.width),
                                 static_cast<std::uint32_t>(options.height));
  zwlr_layer_surface_v1_set_exclusive_zone(impl_->layerSurface, options.exclusive);
  zwlr_layer_surface_v1_set_margin(impl_->layerSurface, 0, 0, options.marginBottom, 0);
  zwlr_layer_surface_v1_set_keyboard_interactivity(
      impl_->layerSurface, options.keyboard ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE
                           : options.onDemand
                               ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND
                               : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
  wl_surface_commit(impl_->surface);
}

void Surface::setInputArea(std::optional<std::vector<SkIRect>> area) {
  if (impl_->inputArea == area) {
    return;
  }
  impl_->inputArea = std::move(area);
  impl_->applyInputArea();
  if (impl_->surface && impl_->isConfigured) {
    wl_surface_commit(impl_->surface);
  }
}

void Surface::redraw() {
  impl_->dirty = true;
  impl_->schedule();
}

void Surface::hold(bool held) {
  if (impl_->held == held) {
    return;
  }
  impl_->held = held;
  if (!held) {
    impl_->schedule();
  }
}

void Surface::flush() {
  impl_->held = false;
  if (!impl_->isConfigured) {
    return;  // the first configure draws it
  }
  // A hidden surface is given no frames, so the one awaited is not waited for.
  if (impl_->frameCallback) {
    wl_callback_destroy(impl_->frameCallback);
    impl_->frameCallback = nullptr;
  }
  impl_->drawTimer.reset();
  impl_->dirty = true;
  impl_->draw();
}

void Surface::minimize() {
  if (impl_->toplevel) {
    xdg_toplevel_set_minimized(impl_->toplevel);
  }
}

void Surface::activate(const std::string& token) {
  if (impl_->display.activation && impl_->surface && !token.empty()) {
    xdg_activation_v1_activate(impl_->display.activation, token.c_str(), impl_->surface);
  }
}

void Surface::requestToken(std::function<void(const std::string&)> done) {
  Impl* impl = impl_.get();
  if (!impl->display.activation || !impl->surface) {
    done({});
    return;
  }
  if (impl->token) {
    xdg_activation_token_v1_destroy(impl->token);
  }
  impl->tokenDone = std::move(done);
  impl->token = xdg_activation_v1_get_activation_token(impl->display.activation);
  static const xdg_activation_token_v1_listener kToken = {
      .done =
          [](void* data, xdg_activation_token_v1* answered, const char* value) {
            auto* owner = static_cast<Impl*>(data);
            xdg_activation_token_v1_destroy(answered);
            owner->token = nullptr;
            if (const auto waiting = std::exchange(owner->tokenDone, nullptr)) {
              waiting(value);
            }
          },
  };
  xdg_activation_token_v1_add_listener(impl->token, &kToken, impl);
  if (impl->display.seat) {
    xdg_activation_token_v1_set_serial(impl->token, impl->display.serial, impl->display.seat);
  }
  xdg_activation_token_v1_set_surface(impl->token, impl->surface);
  xdg_activation_token_v1_commit(impl->token);
}

void Surface::Impl::copy(const std::string& text) {
  display.offer({{"text/plain;charset=utf-8", text}});
}

void Surface::Impl::startDrag(int touch, DragContent content) {
  display.startDrag(*this, touch, std::move(content));
}

void Surface::Impl::dragAnswerChanged(DragAction answer) {
  if (display.incoming && display.incoming->surface == this) {
    display.reply(answer);
  }
}

void Surface::Impl::paste(std::function<void(std::string)> done) {
  for (const char* type : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"}) {
    const auto& types = display.selectionTypes;
    if (std::find(types.begin(), types.end(), type) != types.end()) {
      display.read(type, std::move(done));
      return;
    }
  }
}

}  // namespace veyrune::toolkit
