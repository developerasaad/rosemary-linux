// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct LoginState {
  bool canPowerOff = false;
  bool canRestart = false;
  // The logind session of this user, which the polkit agent registers for.
  std::string session;
  bool canSuspend = false;

  bool operator==(const LoginState&) const = default;
};

// The session, power off and restart, through logind.
class Login {
 public:
  // session is a logind session id. Without one it is XDG_SESSION_ID, or the
  // graphical session of the user, as for a systemd user service.
  explicit Login(std::string session = {});
  ~Login();

  // Empty while logind is unavailable.
  const std::optional<LoginState>& state() const;
  Signal& changed();

  // logind asks for the session to be locked, for example after lock().
  Signal& lockRequested();
  // Has logind wait before it suspends until releaseSleepDelay(), so that the
  // session can be locked first. The delay is taken again after each resume.
  void delaySleep();
  // logind is about to suspend. Only signalled after delaySleep().
  Signal& sleepRequested();
  void releaseSleepDelay();

  void lock(Completion done);
  void powerOff(Completion done);
  void restart(Completion done);
  void suspend(Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
