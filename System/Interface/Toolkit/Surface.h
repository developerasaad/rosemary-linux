// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A view tree on a surface of its own, drawn with Skia on OpenGL ES as the
// compositor's frame callbacks allow: an application's window, one of the
// system's layer surfaces, or the lock screen.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Result.h"
#include "Interface/Toolkit/Display.h"
#include "Interface/Toolkit/Scene.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

struct ext_session_lock_v1;
struct xdg_activation_v1;

namespace veyrune::toolkit {

// A session lock of ext-session-lock-v1, which the lock screen's surfaces belong
// to. The compositor alone decides when the session unlocks.
class SessionLock {
 public:
  // Null without a session lock manager. finished is called if the compositor
  // refuses or ends the lock.
  static std::unique_ptr<SessionLock> acquire(Display& display, std::function<void()> finished);
  ~SessionLock();
  SessionLock(const SessionLock&) = delete;
  SessionLock& operator=(const SessionLock&) = delete;

  ext_session_lock_v1* handle() const { return handle_; }
  // Once the compositor unlocked: gives the lock up as the protocol asks. Its
  // surfaces are destroyed by their owner.
  void unlock();

 private:
  struct Listener;
  SessionLock(ext_session_lock_v1* handle, std::function<void()> finished);

  ext_session_lock_v1* handle_;
  bool confirmed_ = false;  // the compositor showed the lock
  std::function<void()> finished_;
};

// A layer surface of the system. The values of layer and anchor are those of
// wlr-layer-shell.
struct LayerOptions {
  std::uint32_t layer = 2;
  std::uint32_t anchor = 0;
  std::int32_t width = 0;  // 0 spans the anchored edges
  std::int32_t height = 0;
  std::int32_t exclusive = 0;     // -1 ignores other zones
  std::int32_t marginBottom = 0;  // negative reaches past what lies below
  bool keyboard = false;          // takes the keyboard while mapped
  bool onDemand = false;          // may be given the keyboard by a touch
  std::string name = {};
};

class Surface {
 public:
  static foundation::Result<std::unique_ptr<Surface>> layer(Display& display, LayerOptions options,
                                                            const Appearance& appearance,
                                                            std::unique_ptr<View> root,
                                                            bool mapped);
  static foundation::Result<std::unique_ptr<Surface>> window(Display& display,
                                                             const std::string& appId,
                                                             const std::string& title,
                                                             const Appearance& appearance,
                                                             std::unique_ptr<View> root);
  static foundation::Result<std::unique_ptr<Surface>> lock(Display& display,
                                                           ext_session_lock_v1* lock,
                                                           const Appearance& appearance,
                                                           std::unique_ptr<View> root);
  ~Surface();
  Surface(const Surface&) = delete;
  Surface& operator=(const Surface&) = delete;

  Scene& scene();
  SkISize size() const;
  float scale() const;
  // Whether the focused view takes text.
  bool wantsText() const;
  // Whether the field that wants it holds a password.
  bool wantsPassword() const;
  void setOnTextChanged(std::function<void()> callback);
  // The compositor asks the window to close, or removed the layer surface.
  void setOnClose(std::function<void()> callback);
  // The scale of the display, now and as it changes.
  void setOnScale(std::function<void(float)> callback);
  // What of a window the system bars and the keyboard cover, now and as it
  // changes. A window draws behind them; its content keeps clear.
  void setOnInsets(std::function<void(const Insets&)> callback);
  // Calls done once the compositor has given the surface its size, at once if it
  // already has. A later call replaces one that still waits.
  void whenConfigured(std::function<void()> done);
  // Once, after the first frame was committed.
  void setOnDrawn(std::function<void()> callback);

  // Layer surfaces: shows or removes it, changes it, and limits where it takes
  // input (everywhere without an area).
  void setMapped(bool mapped);
  bool mapped() const;
  void update(const LayerOptions& options);
  void setInputArea(std::optional<std::vector<SkIRect>> area);

  // Draws the whole surface again, as when what was shown of it is lost.
  void redraw();

  // While held, nothing new is drawn and what is shown stays, so that a change
  // that takes a while to prepare appears whole. Releasing draws it.
  void hold(bool held);
  // Draws and commits now what the view tree holds, releasing a hold, even
  // while the surface is hidden and no frame is due, as before it is brought to
  // the front.
  void flush();

  // Windows.
  void minimize();
  // Asks to come to the front with a token of the launcher.
  void activate(const std::string& token);
  // A token for a program that this window is about to start or raise; empty
  // without activation.
  void requestToken(std::function<void(const std::string&)> done);

  struct Impl;

 private:
  explicit Surface(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::toolkit
