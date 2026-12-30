// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>

#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Interface/Scene.h"

namespace veyrune::shell {

// A view tree on a layer surface of its own, mapped only while it is shown. The
// views stay as they are while it is not.
class Window final : public graphics::SurfaceDelegate {
 public:
  // Called with the buffer pixels for each logical pixel.
  using Scaled = std::function<void(float)>;

  Window(foundation::MainLoop& loop, std::unique_ptr<ui::View> root, graphics::LayerOptions options,
         Scaled scaled);

  ui::Scene& scene() { return scene_; }
  bool shown() const { return static_cast<bool>(surface_); }
  // Creates the surface, above the others of its layer. Ignored while shown.
  void show(graphics::Display& display);
  // Destroys the surface. Fingers on it are let go. Not from onFrame or onPaint.
  void hide();
  // The size that the next surface asks for; a shown one is created again.
  void resize(graphics::Display& display, SkISize size);

  // What the surface receives, also usable without one.
  void touch(const ui::TouchEvent& event);

  void onResize(graphics::Surface& surface) override;
  void onFrame(graphics::Surface& surface, std::chrono::steady_clock::time_point now) override;
  void onPaint(graphics::Surface& surface, SkCanvas& canvas) override {
    scene_.onPaint(surface, canvas);
  }
  void onTouch(graphics::Surface&, const ui::TouchEvent& event) override { touch(event); }
  void onKey(graphics::Surface& surface, const ui::KeyEvent& event) override {
    scene_.onKey(surface, event);
  }
  void onTextInput(graphics::Surface& surface, const ui::TextInputEvent& event) override {
    scene_.onTextInput(surface, event);
  }
  void onClosed(graphics::Surface& surface) override;
  void onDestroy(graphics::Surface& surface) override { scene_.onDestroy(surface); }

 private:
  void report(const graphics::Surface& surface);

  graphics::LayerOptions options_;
  Scaled scaled_;
  std::map<int, ui::TouchEvent> touches_;  // the fingers that are down
  ui::Scene scene_;
  // Declared last, so that it is destroyed while the scene still exists.
  std::unique_ptr<graphics::LayerSurface> surface_;
};

}  // namespace veyrune::shell
