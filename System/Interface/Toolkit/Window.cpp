// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Window.h"

#include <utility>

namespace veyrune::toolkit {

foundation::Result<std::unique_ptr<Window>> Window::open(foundation::MainLoop& loop,
                                                         const Appearance& appearance,
                                                         std::unique_ptr<View> root,
                                                         Options options) {
  auto display = Display::connect(loop, {});
  if (!display) {
    return display.error();
  }
  auto surface =
      Surface::window(*display.value(), options.appId, options.title, appearance, std::move(root));
  if (!surface) {
    return surface.error();
  }
  return std::unique_ptr<Window>(
      new Window(std::move(display).value(), std::move(surface).value()));
}

}  // namespace veyrune::toolkit
