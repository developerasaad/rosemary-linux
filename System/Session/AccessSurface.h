// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Display.h"
#include "Interface/Scene.h"
#include "Session/AccessScreen.h"

namespace veyrune::session {

// The access screen as a surface sees it, with the display's power and the
// clock. While the display is off, nothing typed or touched reaches the screen.
class AccessSurface final : public graphics::SurfaceDelegate {
 public:
  struct Callbacks {
    // The compositor reports that the display was switched.
    std::function<void(bool on)> powerChanged = {};
    // A touch or a key while the display is off.
    std::function<void()> darkInput = {};
    // The power key, which the screen itself never sees.
    std::function<void()> powerKey = {};
  };

  static foundation::Result<std::unique_ptr<AccessSurface>> create(foundation::MainLoop& loop,
                                                                   graphics::Display& display,
                                                                   bool askUser,
                                                                   Callbacks callbacks);

  AccessScreen& screen() { return screen_; }
  ui::Scene& scene() { return scene_; }

  bool lit() const { return lit_; }
  // Switches the display.
  void setLit(bool on);
  // Keeps the time current while shown and lit.
  void showClock(bool shown);

  // What the surface receives, also usable without one.
  void touch(const ui::TouchEvent& event);
  void key(const ui::KeyEvent& event);

  void onResize(graphics::Surface& surface) override { scene_.onResize(surface); }
  void onFrame(graphics::Surface& surface, std::chrono::steady_clock::time_point now) override {
    scene_.onFrame(surface, now);
  }
  void onPaint(graphics::Surface& surface, SkCanvas& canvas) override {
    scene_.onPaint(surface, canvas);
  }
  void onTouch(graphics::Surface&, const ui::TouchEvent& event) override { touch(event); }
  void onKey(graphics::Surface&, const ui::KeyEvent& event) override { key(event); }
  void onClosed(graphics::Surface& surface) override { scene_.onClosed(surface); }
  void onDestroy(graphics::Surface& surface) override { scene_.onDestroy(surface); }

 private:
  AccessSurface(foundation::MainLoop& loop, std::unique_ptr<AccessScreen> screen,
                Callbacks callbacks);
  void updateClock();

  foundation::MainLoop& loop_;
  Callbacks callbacks_;
  AccessScreen& screen_;  // owned by scene_
  ui::Scene scene_;
  std::unique_ptr<graphics::OutputPower> power_;
  bool lit_ = true;
  bool clockShown_ = false;
  foundation::Source clockTimer_;
};

}  // namespace veyrune::session
