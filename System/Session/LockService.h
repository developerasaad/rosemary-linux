// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Graphics/Display.h"
#include "Session/AccessSurface.h"
#include "Session/LockMachine.h"
#include "Session/Pam.h"

namespace veyrune::session {

// The lock screen of a session: carries out what the LockMachine decides, with
// the compositor's session lock, the display, the idle timer and PAM. The lock
// ends only when PAM accepts the password. If the process ends while locked, the
// compositor stays locked and the next one takes the lock again, which the
// marker file tells it to.
class LockService {
 public:
  struct Options {
    std::filesystem::path marker;  // exists while the session must be locked
    std::chrono::milliseconds idleTimeout = std::chrono::seconds(60);
  };

  // Takes the lock again when the marker exists. authenticator must outlive the
  // service.
  static foundation::Result<std::unique_ptr<LockService>> create(foundation::MainLoop& loop,
                                                                 graphics::Display& display,
                                                                 Authenticator& authenticator,
                                                                 Options options);

  LockService(const LockService&) = delete;
  LockService& operator=(const LockService&) = delete;
  ~LockService();

  // logind asks to lock, as for the power key.
  void lockSignal();
  // Locks before the system sleeps; secured is called once the lock is
  // confirmed.
  void sleep(std::function<void()> secured);

  LockPhase phase() const { return machine_.phase(); }
  bool displayOn() const { return machine_.displayOn(); }
  AccessSurface& surface() { return *surface_; }

 private:
  LockService(foundation::MainLoop& loop, graphics::Display& display, Authenticator& authenticator,
              Options options);
  foundation::Result<void> initialize();
  // Carries out the commands in order, after those that are pending.
  void run(LockMachine::Commands commands);
  void execute(const Command& command);
  void acquireLock();
  void restartIdleTimer();
  void reportSecured();

  foundation::MainLoop& loop_;
  graphics::Display& display_;
  Authenticator& authenticator_;
  Options options_;
  LockMachine machine_;
  std::deque<Command> pending_;
  bool running_ = false;
  std::function<void()> secured_;
  std::unique_ptr<AccessSurface> surface_;  // outlives the lock's surfaces
  std::unique_ptr<graphics::SessionLock> lock_;
  std::unique_ptr<graphics::IdleTimer> idle_;
  foundation::Source retry_;
};

}  // namespace veyrune::session
