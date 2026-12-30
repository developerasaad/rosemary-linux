// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The first-party applications that the root presentation opens. The composition
// root builds them, so the operating system's interface does not link them.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::screens {

struct Context;

// What the root gives an application it opens.
struct ApplicationHost {
  foundation::MainLoop& loop;
  // The top of the application's area, below the status bar.
  float top;
  // The compositor's clipboard.
  std::function<void(std::string)> copy;
  std::function<void(std::function<void(std::string)>)> paste;
  // Ends the application's screen; the root then shows Home.
  std::function<void()> close;
};

struct Applications {
  // Settings, opened at the named screen; an empty name is its first screen.
  std::function<std::unique_ptr<ui::View>(Context& context, float top, const std::string& screen)>
      settings;
  std::function<std::unique_ptr<ui::View>(ApplicationHost host)> terminal;
};

}  // namespace veyrune::screens
