// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The greeter's side of greetd's IPC protocol: messages of a native-endian
// 32-bit length and a JSON object. greetd does the PAM transaction.
#pragma once

#include <functional>
#include <list>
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
  Verdict verdict = Verdict::Error;
  std::string message;  // why, for the journal
};

foundation::Result<foundation::UniqueFd> connectGreetd(const std::string& path);

// Authenticates user: create_session and the password for the one hidden prompt.
// On success the session waits for greetdStart() or greetdCancel(). Replies are
// untrusted; anything unexpected is an Error, and a failed attempt is cancelled.
// Both calls block while greetd works.
LoginResult greetdAuthenticate(int socket, const std::string& user, const Secret& password);
// Starts the authenticated session, which runs once the login screen exits. A
// session that cannot start is cancelled.
LoginResult greetdStart(int socket, const SessionCommand& session);
void greetdCancel(int socket);

// The login screen's authority: greetd checks the password, and starts the user's
// session only when start() is called, so that a dropped attempt starts nothing.
class GreetdAuthenticator final : public Authenticator {
 public:
  GreetdAuthenticator(foundation::MainLoop& loop, std::string socket, SessionCommand session);
  ~GreetdAuthenticator() override;

  // The account that authenticate() logs in.
  void setUser(std::string user) { user_ = std::move(user); }
  void authenticate(Secret password, Done done) override;
  // Starts the session of the last successful authentication.
  void start(Done done);
  // Drops that session.
  void cancel();

 private:
  // Runs work on a thread of its own, then then() on the loop unless this object
  // has gone.
  void run(std::function<LoginResult()> work, std::function<void(LoginResult)> then);
  foundation::MainLoop& loop_;
  std::string socket_;
  SessionCommand session_;
  std::string user_;
  // The connection of an authenticated session that was neither started nor
  // cancelled.
  std::shared_ptr<foundation::UniqueFd> pending_;
  // Results that arrive after destruction find this gone.
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  std::list<std::jthread> workers_;
};

}  // namespace veyrune::auth
