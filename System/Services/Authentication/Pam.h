// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <list>
#include <memory>
#include <string>
#include <thread>

#include "Foundation/MainLoop.h"
#include "Services/Authentication/LockMachine.h"
#include "Services/Authentication/Secret.h"

namespace veyrune::auth {

// The PAM service of the lock screen.
inline constexpr const char* kPamService = "veyrune-lock";

// Authenticates user with the PAM service and checks the account. Blocks, and
// only returns Success when PAM says so. An empty password is rejected.
Verdict pamCheck(const std::string& service, const std::string& user, const Secret& password);

class Authenticator {
 public:
  using Done = std::function<void(Verdict)>;

  virtual ~Authenticator() = default;
  // Checks the password and calls done later on the loop's thread. It is not
  // called if the Authenticator is destroyed first.
  virtual void authenticate(Secret password, Done done) = 0;
};

// pamCheck() on a worker thread, as PAM blocks and delays failures.
class PamAuthenticator final : public Authenticator {
 public:
  PamAuthenticator(foundation::MainLoop& loop, std::string service, std::string user);
  // Waits for the checks that are still running.
  ~PamAuthenticator() override;

  void authenticate(Secret password, Done done) override;

 private:
  foundation::MainLoop& loop_;
  std::string service_;
  std::string user_;
  // Results that arrive after destruction find this gone.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::list<std::jthread> threads_;
};

// The user name of this process.
std::string currentUser();

}  // namespace veyrune::auth
