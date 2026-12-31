// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The greeter's side of greetd's protocol against a fake greetd.
#include "Services/Authentication/Greetd.h"

#include <gtest/gtest.h>
#include <sys/socket.h>

#include <string>
#include <utility>
#include <vector>

#include "FakeGreetd.h"

namespace veyrune::auth {
namespace {

using test::FakeGreetd;
using test::frame;
using test::kAuthError;
using test::kSecretPrompt;
using test::kSuccess;
using test::Request;

struct Attempt {
  LoginResult result;
  std::vector<Request> requests;
};

// Authenticates and, on success, starts the session, as the login screen does.
Attempt login(const std::string& password, std::vector<std::string> replies) {
  int ends[2] = {-1, -1};
  EXPECT_EQ(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends), 0);
  foundation::UniqueFd client(ends[0]);
  FakeGreetd greetd(foundation::UniqueFd(ends[1]), std::move(replies));
  Secret secret;
  EXPECT_TRUE(secret.append(password));
  Attempt attempt;
  attempt.result = greetdAuthenticate(client.get(), "sam", secret);
  if (attempt.result.verdict == Verdict::Success) {
    attempt.result =
        greetdStart(client.get(), {.command = {"/usr/bin/start", "--now"}, .environment = {"A=1"}});
  }
  client.reset();
  attempt.requests = greetd.requests();
  return attempt;
}

std::vector<std::string> types(const std::vector<Request>& requests) {
  std::vector<std::string> result;
  for (const Request& request : requests) {
    result.push_back(request.at("type"));
  }
  return result;
}

TEST(Greetd, LogsInAndStartsTheSession) {
  const std::string password = "p\"a\\s\ts\x01w\xc3\xb6rd";
  const Attempt attempt = login(password, {kSecretPrompt, kSuccess, kSuccess});
  EXPECT_EQ(attempt.result.verdict, Verdict::Success) << attempt.result.message;
  EXPECT_EQ(
      types(attempt.requests),
      (std::vector<std::string>{"create_session", "post_auth_message_response", "start_session"}));
  ASSERT_EQ(attempt.requests.size(), 3U);
  EXPECT_EQ(attempt.requests[0].at("username"), "sam");
  EXPECT_EQ(attempt.requests[1].at("response"), password);
  EXPECT_EQ(attempt.requests[2].at("cmd"), "/usr/bin/start|--now");
  EXPECT_EQ(attempt.requests[2].at("env"), "A=1");
}

TEST(Greetd, RejectsAWrongPasswordAndCancels) {
  const Attempt attempt = login("wrong", {kSecretPrompt, kAuthError, kSuccess});
  EXPECT_EQ(attempt.result.verdict, Verdict::Rejected);
  EXPECT_EQ(
      types(attempt.requests),
      (std::vector<std::string>{"create_session", "post_auth_message_response", "cancel_session"}));
}

TEST(Greetd, AcknowledgesMessagesWithoutAnAnswer) {
  const std::string info =
      frame(R"({"type":"auth_message","auth_message_type":"info","auth_message":"Welcome"})");
  const Attempt attempt = login("p", {info, kSecretPrompt, kSuccess, kSuccess});
  EXPECT_EQ(attempt.result.verdict, Verdict::Success) << attempt.result.message;
  ASSERT_EQ(attempt.requests.size(), 4U);
  EXPECT_EQ(attempt.requests[1].at("response"), "(null)");
  EXPECT_EQ(attempt.requests[2].at("response"), "p");
}

TEST(Greetd, DoesNotGuessAnswersToOtherPrompts) {
  const std::string visible =
      frame(R"({"type":"auth_message","auth_message_type":"visible","auth_message":"Code:"})");
  for (const auto& replies : {std::vector<std::string>{visible, kSuccess},
                              std::vector<std::string>{kSecretPrompt, kSecretPrompt, kSuccess}}) {
    const Attempt attempt = login("p", replies);
    EXPECT_EQ(attempt.result.verdict, Verdict::Error);
    EXPECT_EQ(attempt.requests.back().at("type"), "cancel_session");
  }
}

TEST(Greetd, NeverTakesABrokenReplyForSuccess) {
  const std::vector<std::string> broken = {
      frame("{"),
      frame("[1]"),
      frame(R"({"type":1})"),
      frame(R"({"type":"succes"})"),
      frame(R"({"type":"auth_message","auth_message_type":"secret"})"),
      std::string("\xff\xff\xff\x7f", 4),  // an oversized length
      frame(R"({"type":"success"})").substr(0, 6),
      "",  // the connection closes
  };
  for (const std::string& reply : broken) {
    SCOPED_TRACE(reply);
    EXPECT_EQ(login("p", {reply}).result.verdict, Verdict::Error);
    EXPECT_EQ(login("p", {kSecretPrompt, reply}).result.verdict, Verdict::Error);
    EXPECT_EQ(login("p", {kSecretPrompt, kSuccess, reply}).result.verdict, Verdict::Error);
  }
}

TEST(Greetd, FailsWhenTheSessionDoesNotStart) {
  const std::string error =
      frame(R"({"type":"error","error_type":"error","description":"no such file"})");
  const Attempt attempt = login("p", {kSecretPrompt, kSuccess, error, kSuccess});
  EXPECT_EQ(attempt.result.verdict, Verdict::Error);
  EXPECT_NE(attempt.result.message.find("no such file"), std::string::npos);
  EXPECT_EQ(attempt.requests.back().at("type"), "cancel_session");
}

TEST(Greetd, StartsNothingForADroppedAttempt) {
  int ends[2] = {-1, -1};
  ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends), 0);
  foundation::UniqueFd client(ends[0]);
  FakeGreetd greetd(foundation::UniqueFd(ends[1]), {kSecretPrompt, kSuccess, kSuccess});
  Secret secret;
  ASSERT_TRUE(secret.append("p"));
  EXPECT_EQ(greetdAuthenticate(client.get(), "sam", secret).verdict, Verdict::Success);
  greetdCancel(client.get());
  client.reset();
  EXPECT_EQ(
      types(greetd.requests()),
      (std::vector<std::string>{"create_session", "post_auth_message_response", "cancel_session"}));
}

TEST(Greetd, FailsWithoutASocket) {
  EXPECT_FALSE(connectGreetd(""));
  EXPECT_FALSE(connectGreetd("/nonexistent/greetd.sock"));
}

}  // namespace
}  // namespace veyrune::auth
