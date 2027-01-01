// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// One screen of Files, on the application's own background, which reaches behind
// the system bars; its content keeps clear of them.

#pragma once

#include <functional>
#include <string>

#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Input.h"

namespace veyrune::files {

class Screen : public toolkit::ScreenPanel {
 public:
  // Ctrl and function keys that no text field took.
  virtual bool handleShortcut(const toolkit::KeyEvent&) { return false; }
  // Ends something of the screen's own, such as a selection or a search, as
  // Back does first; false when there is nothing.
  virtual bool back() { return false; }
  // A preference, the clipboard or the way the screen is reached changed.
  virtual void update() {}
  // The folder that the screen shows, for those that show one.
  virtual std::string uri() const { return {}; }
  // What asking Files for this screen looks like, such as "trash:" or a folder's
  // URI.
  virtual std::string destination() const = 0;
  // Calls done once what the screen shows has been read, so that it appears
  // filled.
  virtual void whenReady(std::function<void()> done) { done(); }
};

}  // namespace veyrune::files
