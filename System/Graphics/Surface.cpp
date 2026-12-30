// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Surface.h"

#include <glib.h>

#include <utility>

#include "Graphics/Connection.h"
#include "Graphics/Display.h"
#include "Graphics/Renderer.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkSurface.h"

namespace veyrune::graphics {

Surface::Surface(Display& display, SurfaceDelegate& delegate)
    : display_(display), proxies_(std::make_unique<SurfaceProxies>()), delegate_(delegate) {
  Connection& connection = *display.connection_;
  proxies_->surface.reset(wl_compositor_create_surface(connection.compositor.get()));
  static const wl_surface_listener surfaceListener = {
      .enter = [](void*, wl_surface*, wl_output*) {},
      .leave = [](void*, wl_surface*, wl_output*) {},
      .preferred_buffer_scale =
          [](void* data, wl_surface*, std::int32_t factor) {
            Surface* self = static_cast<Surface*>(data);
            // The fractional scale is exact where the compositor provides it.
            if (!self->proxies_->fractionalScale) {
              self->setScale(factor * 120);
            }
          },
      .preferred_buffer_transform = [](void*, wl_surface*, std::uint32_t) {}};
  wl_surface_add_listener(proxies_->surface.get(), &surfaceListener, this);
  proxies_->viewport.reset(
      wp_viewporter_get_viewport(connection.viewporter.get(), proxies_->surface.get()));
  if (connection.fractionalScale) {
    proxies_->fractionalScale.reset(wp_fractional_scale_manager_v1_get_fractional_scale(
        connection.fractionalScale.get(), proxies_->surface.get()));
    static const wp_fractional_scale_v1_listener scaleListener = {
        .preferred_scale = [](void* data, wp_fractional_scale_v1*, std::uint32_t scale) {
          static_cast<Surface*>(data)->setScale(static_cast<int>(scale));
        }};
    wp_fractional_scale_v1_add_listener(proxies_->fractionalScale.get(), &scaleListener, this);
  }
}

Surface::~Surface() {
  delegate_.onDestroy(*this);
  display_.forget(*this);
}

void Surface::setTextInput(std::optional<TextInputState> state) {
  if (state == textInput_) {
    return;
  }
  textInput_ = std::move(state);
  display_.updateTextInput(*this);
}

void Surface::invalidate(const SkIRect& rect) {
  scheduler_.damage(rect);
  schedule();
}

void Surface::requestFrame() {
  scheduler_.requestFrame();
  schedule();
}

void Surface::configure(SkISize size) {
  if (size.isEmpty()) {
    return;
  }
  if (size != size_ || !target_) {
    size_ = size;
    scheduler_.resize(size);
    applySize();
    if (!target_) {
      return;
    }
    delegate_.onResize(*this);
  }
  // A commit applies the acknowledged configure.
  invalidate();
}

void Surface::setScale(int scale120) {
  if (scale120 <= 0 || scale120 == scale120_) {
    return;
  }
  scale120_ = scale120;
  if (target_) {
    applySize();
    invalidate();
  }
}

void Surface::applySize() {
  pixels_ = bufferSize(size_, scale120_);
  wp_viewport_set_destination(proxies_->viewport.get(), size_.width(), size_.height());
  history_.clear();
  if (target_) {
    target_->resize(pixels_);
    return;
  }
  auto target = display_.renderer_->createTarget(proxies_->surface.get(), pixels_);
  if (!target) {
    display_.fail(target.error());
    return;
  }
  target_ = std::move(target).value();
}

void Surface::closed() {
  scheduler_.resize(SkISize::MakeEmpty());
  drawTask_.reset();
  delegate_.onClosed(*this);
}

void Surface::schedule() {
  if (!drawTask_ && scheduler_.ready()) {
    drawTask_ = display_.loop_.after(std::chrono::milliseconds(0), [this] {
      drawTask_.reset();
      draw();
    });
  }
}

void Surface::awaitFrame() {
  proxies_->frame.reset(wl_surface_frame(proxies_->surface.get()));
  static const wl_callback_listener listener = {
      .done = [](void* data, wl_callback*, std::uint32_t) {
        Surface* self = static_cast<Surface*>(data);
        self->proxies_->frame.reset();
        self->scheduler_.frameDone();
        self->draw();
      }};
  wl_callback_add_listener(proxies_->frame.get(), &listener, this);
  scheduler_.waitForFrame();
}

void Surface::draw() {
  if (!scheduler_.ready() || !target_) {
    return;
  }
  const auto start = std::chrono::steady_clock::now();
  scheduler_.takeFrameRequest();
  delegate_.onFrame(*this, start);
  if (!scheduler_.damaged()) {
    if (scheduler_.frameRequested()) {
      awaitFrame();
      wl_surface_commit(proxies_->surface.get());
    }
    return;
  }
  display_.releaseRead();
  auto buffer = target_->begin();
  if (!buffer) {
    display_.fail(buffer.error());
    return;
  }
  SkSurface* skia = buffer.value().surface;
  if (!skia) {
    // Every buffer is in use; try again at the next frame.
    awaitFrame();
    wl_surface_commit(proxies_->surface.get());
    return;
  }
  const SkRegion damage = toBufferRegion(scheduler_.takeDamage(), size_, pixels_);
  const SkRegion repaint = history_.repaintFor(damage, buffer.value().age, pixels_);
  SkCanvas& canvas = *skia->getCanvas();
  const int saved = canvas.save();
  canvas.clipRegion(repaint);
  canvas.clear(SK_ColorTRANSPARENT);
  canvas.scale(static_cast<float>(pixels_.width()) / static_cast<float>(size_.width()),
               static_cast<float>(pixels_.height()) / static_cast<float>(size_.height()));
  delegate_.onPaint(*this, canvas);
  canvas.restoreToCount(saved);
  awaitFrame();
  if (auto shown = target_->present(damage); !shown) {
    display_.fail(shown.error());
    return;
  }
  if (display_.frameStats_) {
    const std::chrono::duration<double, std::milli> elapsed =
        std::chrono::steady_clock::now() - start;
    g_message("frame of %dx%d: %.2f ms", pixels_.width(), pixels_.height(), elapsed.count());
  }
}

}  // namespace veyrune::graphics
