// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The compositor: outputs, input, application windows, system gestures, window
// transitions and recents, the session lock, and the channel to the graphical
// interface that it starts and restarts. It draws nothing of the system itself
// but the windows in transition. Authentication and the system's lifecycle are
// its delegate's.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/UniqueFd.h"
#include "Graphics/Input.h"
#include "Graphics/SessionMode.h"

namespace veyrune::graphics {

// What the owner of the compositor decides. All calls arrive on the loop's thread.
class CompositorDelegate {
 public:
  virtual ~CompositorDelegate() = default;
  // A hardware key. True when the system took it; otherwise it goes to the
  // focused client.
  virtual bool key(const KeyEvent& event) = 0;
  // The user touched the screen or pressed a key. False to drop the input, as
  // while the display is off.
  virtual bool userInput() = 0;
  // A frame that shows only the lock is on the display, or there is none to show.
  virtual void lockPresented() = 0;
  // Requests of the interface.
  virtual void passwordSubmitted(std::string user, foundation::UniqueFd password) = 0;
  virtual void setupCompleted(std::string user, foundation::UniqueFd password) = 0;
  virtual void lockRequested() = 0;
  virtual void suspendRequested() = 0;
  virtual void restartRequested() = 0;
  virtual void powerOffRequested() = 0;
  virtual void logOutRequested() = 0;
  // The interface ended too often to be started again.
  virtual void interfaceFailed() = 0;
  // The GPU was reset and no new renderer could be made.
  virtual void graphicsFailed() = 0;
};

class Compositor {
 public:
  struct Options {
    float scale = 1;         // buffer pixels for each logical pixel
    float cornerRadius = 0;  // of the display, in logical pixels
    bool x11 = false;        // also run X11 applications, through Xwayland
    // Screen capture and the test control, for tests only.
    bool testHooks = false;
    SessionMode mode = SessionMode::Session;
    std::string user = {};                    // that the lock screen signs in
    std::vector<std::string> interface = {};  // the interface program and arguments
  };

  // Creates the backend and the renderer and opens the Wayland socket. The
  // delegate and the loop must outlive the compositor.
  static foundation::Result<std::unique_ptr<Compositor>> create(foundation::MainLoop& loop,
                                                                CompositorDelegate& delegate,
                                                                Options options);
  ~Compositor();
  Compositor(const Compositor&) = delete;
  Compositor& operator=(const Compositor&) = delete;

  // Starts the backend and the interface.
  foundation::Result<void> start();

  const std::string& socket() const;
  // The X11 display for applications; empty without Xwayland.
  std::string x11Display() const;

  void setDisplayOn(bool on);
  bool displayOn() const;
  // Locking takes effect at once: nothing but the lock is shown or given input,
  // until this is called with false after an authentication.
  void setLocked(bool locked);
  void setAuthentication(bool busy, const std::string& message);
  void showMessage(const std::string& message);
  void showPowerMenu();
  void volumeKey(int direction);
  // user is the account that the lock screen signs in.
  void setMode(SessionMode mode, std::string user);
  // An application keeps the display awake, as a video player does.
  bool idleInhibited() const;
  // Asks every window to close and calls done once they have, or after a while.
  void closeApplications(std::function<void()> done);
  // One line of the test control; only with test hooks.
  void control(const std::string& line);

  struct Impl;

 private:
  explicit Compositor(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::graphics
