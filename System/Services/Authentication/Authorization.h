// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

// An action that polkit wants the user to authenticate for.
struct AuthenticationRequest {
  std::uint64_t id = 0;
  std::string actionId;
  std::string message;
  std::string iconName;
  std::string user;    // whose password is asked for
  std::string prompt;  // what PAM asks, such as "Password:"
  bool echo = false;   // whether the answer may be shown while it is typed
  bool awaitingResponse = false;
  std::string error;  // why the previous answer was not accepted

  bool operator==(const AuthenticationRequest&) const = default;
};

struct AuthorizationState {
  std::optional<AuthenticationRequest> request;

  bool operator==(const AuthorizationState&) const = default;
};

// The polkit authentication agent of a session, using libpolkit-agent. Requests
// are shown one at a time. The library blocks while it talks to polkit, so it
// runs on a thread of its own; this class is used from the loop's thread only.
class Authorization {
 public:
  // session is the logind session id to be the agent of.
  Authorization(foundation::MainLoop& loop, std::string session);
  ~Authorization();

  // Empty while the agent is not registered with polkit.
  const std::optional<AuthorizationState>& state() const;
  Signal& changed();

  // The response is not logged or kept.
  void respond(std::uint64_t id, std::string response);
  void cancel(std::uint64_t id);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
