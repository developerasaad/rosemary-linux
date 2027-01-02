// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A view tree in a Wayland window of its own, for applications: an xdg toplevel
// drawn with Skia on OpenGL ES, with touch, pointer and keyboard input,
// text-input-v3 for the on-screen keyboard and the clipboard.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Interface/Toolkit/Display.h"
#include "Interface/Toolkit/Scene.h"
#include "Interface/Toolkit/Surface.h"

namespace veyrune::toolkit {

class Window {
 public:
  struct Options {
    std::string appId;
    std::string title;
  };

  static foundation::Result<std::unique_ptr<Window>> open(foundation::MainLoop& loop,
                                                          const Appearance& appearance,
                                                          std::unique_ptr<View> root,
                                                          Options options);
  ~Window() = default;
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  Scene& scene() { return surface_->scene(); }
  // The compositor asks the window to close. A lost connection quits the loop.
  void setOnClose(std::function<void()> callback) { surface_->setOnClose(std::move(callback)); }
  // The scale of the display, now and as it changes.
  void setOnScale(std::function<void(float)> callback) {
    surface_->setOnScale(std::move(callback));
  }
  void setOnInsets(std::function<void(const Insets&)> callback) {
    surface_->setOnInsets(std::move(callback));
  }
  // As Surface::whenConfigured.
  void whenConfigured(std::function<void()> done) { surface_->whenConfigured(std::move(done)); }
  void minimize() { surface_->minimize(); }
  // As Surface::hold.
  void hold(bool held) { surface_->hold(held); }
  // As Surface::flush.
  void flush() { surface_->flush(); }
  void copy(std::string text) { display_->copy(std::move(text)); }
  // Calls done with the clipboard's text; not called when it holds none.
  void paste(std::function<void(std::string)> done) { display_->paste(std::move(done)); }
  // The clipboard in several formats, as Display's.
  void offer(std::map<std::string, std::string> formats) { display_->offer(std::move(formats)); }
  const std::vector<std::string>& selectionTypes() const { return display_->selectionTypes(); }
  void read(const std::string& type, std::function<void(std::string)> done) {
    display_->read(type, std::move(done));
  }
  void setOnSelection(std::function<void()> callback) {
    display_->setOnSelection(std::move(callback));
  }
  void requestToken(std::function<void(const std::string&)> done) {
    surface_->requestToken(std::move(done));
  }
  // Comes to the front with an activation token.
  void activate(const std::string& token) { surface_->activate(token); }

 private:
  Window(std::unique_ptr<Display> display, std::unique_ptr<Surface> surface)
      : display_(std::move(display)), surface_(std::move(surface)) {}
  // The surface goes before its display.
  std::unique_ptr<Display> display_;
  std::unique_ptr<Surface> surface_;
};

}  // namespace veyrune::toolkit
