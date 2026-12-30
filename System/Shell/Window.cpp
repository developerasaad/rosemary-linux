// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Window.h"

#include <utility>

#include "Interface/Appearance.h"

namespace veyrune::shell {

Window::Window(foundation::MainLoop& loop, std::unique_ptr<ui::View> root,
               graphics::LayerOptions options, Scaled scaled)
    : options_(std::move(options)),
      scaled_(std::move(scaled)),
      scene_(loop, ui::Appearance::darkGraphite(), std::move(root)) {}

void Window::show(graphics::Display& display) {
  if (!surface_) {
    surface_ = display.createLayerSurface(options_, *this);
  }
}

void Window::hide() {
  // The compositor sends nothing more about a destroyed surface.
  while (!touches_.empty()) {
    ui::TouchEvent cancel = touches_.begin()->second;
    cancel.phase = ui::TouchPhase::Cancel;
    touch(cancel);
  }
  surface_.reset();
}

void Window::resize(graphics::Display& display, SkISize size) {
  if (size == options_.size) {
    return;
  }
  options_.size = size;
  if (shown()) {
    hide();
    show(display);
  }
}

void Window::touch(const ui::TouchEvent& event) {
  if (event.phase == ui::TouchPhase::Down || event.phase == ui::TouchPhase::Motion) {
    touches_.insert_or_assign(event.id, event);
  } else {
    touches_.erase(event.id);
  }
  scene_.touch(event);
}

void Window::report(const graphics::Surface& surface) {
  if (scaled_) {
    scaled_(static_cast<float>(surface.scale120()) / 120);
  }
}

void Window::onResize(graphics::Surface& surface) {
  report(surface);
  scene_.onResize(surface);
}

void Window::onFrame(graphics::Surface& surface, std::chrono::steady_clock::time_point now) {
  report(surface);
  scene_.onFrame(surface, now);
}

void Window::onClosed(graphics::Surface& surface) {
  scene_.onClosed(surface);
  touches_.clear();
  surface_.reset();
}

}  // namespace veyrune::shell
