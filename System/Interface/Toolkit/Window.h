// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A view tree in a Wayland window of its own, for applications: an xdg toplevel
// drawn with Skia on OpenGL ES, with touch, pointer and keyboard input,
// text-input-v3 for the on-screen keyboard and the clipboard.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Interface/Toolkit/Scene.h"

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
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  Scene& scene();
  // The compositor asks the window to close. A lost connection quits the loop.
  void setOnClose(std::function<void()> callback);
  // The scale of the display, now and as it changes.
  void setOnScale(std::function<void(float)> callback);
  void copy(std::string text);
  // Calls done with the clipboard's text; not called when it holds none.
  void paste(std::function<void(std::string)> done);

 private:
  struct Impl;
  explicit Window(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::toolkit
