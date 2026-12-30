// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The greeter's side of greetd's IPC protocol: messages of a native-endian
// 32-bit length and a JSON object. greetd does the PAM transaction.
#pragma once

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/UniqueFd.h"
#include "Services/Authentication/LockMachine.h"
#include "Services/Authentication/Pam.h"
#include "Services/Authentication/Secret.h"

namespace veyrune::auth {

// The largest reply accepted from greetd.
inline constexpr std::size_t kMaxReplyBytes = 64 * 1024;

// What greetd runs after a successful login, through a shell.
struct SessionCommand {
  std::vector<std::string> command;
  std::vector<std::string> environment;  // NAME=value
};

struct LoginResult {
  // Success only once greetd accepted the session command.
  Verdict verdict = Verdict::Error;
  std::string message;  // why, for the journal
};

foundation::Result<foundation::UniqueFd> connectGreetd(const std::string& path);

// Logs user in and starts the session: create_session, the password for the one
// hidden prompt, then start_session. Replies are untrusted; anything unexpected
// is an Error, and a failed attempt is cancelled. Blocks while greetd works.
LoginResult greetdLogin(int socket, const std::string& user, const Secret& password,
                        const SessionCommand& session);

// The login screen's authority: greetd checks the password and, on success,
// starts the user's session once the login screen exits.
class GreetdAuthenticator final : public Authenticator {
 public:
  GreetdAuthenticator(foundation::MainLoop& loop, std::string socket, SessionCommand session);
  ~GreetdAuthenticator() override;

  // The account that authenticate() logs in.
  void setUser(std::string user) { user_ = std::move(user); }
  void authenticate(Secret password, Done done) override;

 private:
  foundation::MainLoop& loop_;
  std::string socket_;
  SessionCommand session_;
  std::string user_;
  // Results that arrive after destruction find this gone.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::jthread worker_;
};

}  // namespace veyrune::auth
