// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Display.h"
#include "Session/AccessSurface.h"
#include "Session/Greetd.h"

namespace veyrune::session {

// The login screen, run by greetd in its own compositor. greetd checks the
// password and starts the session, after which the greeter ends.
class Greeter {
 public:
  struct Options {
    std::string greetdSocket;  // GREETD_SOCK
    std::string userName;      // filled in at start
    SessionCommand session;
    std::chrono::milliseconds idleTimeout = std::chrono::seconds(60);
  };

  // started is called once greetd accepted the session.
  static foundation::Result<std::unique_ptr<Greeter>> create(foundation::MainLoop& loop,
                                                             graphics::Display& display,
                                                             Options options,
                                                             std::function<void()> started);

  Greeter(const Greeter&) = delete;
  Greeter& operator=(const Greeter&) = delete;
  // Waits for a login that is running.
  ~Greeter();

  AccessSurface& surface() { return *surface_; }

 private:
  Greeter(foundation::MainLoop& loop, graphics::Display& display, Options options,
          std::function<void()> started);
  foundation::Result<void> initialize();
  void login();
  void finished(const LoginResult& result);
  void blank();
  void wake();

  foundation::MainLoop& loop_;
  graphics::Display& display_;
  Options options_;
  std::function<void()> started_;
  bool busy_ = false;
  std::unique_ptr<AccessSurface> surface_;  // outlives the layer surface
  std::unique_ptr<graphics::LayerSurface> layer_;
  std::unique_ptr<graphics::IdleTimer> idle_;
  // Results that arrive after destruction find this gone.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::jthread worker_;
};

// The first regular user of the system, for the login screen; empty if none.
std::string firstRegularUser();

}  // namespace veyrune::session
