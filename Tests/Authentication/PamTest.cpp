// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// PAM with the lock screen's service file, as the unprivileged user that
// Build/test.sh creates, so that unix_chkpwd checks the password as on a phone.
#include "Services/Authentication/Pam.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Foundation/MainLoop.h"

namespace veyrune::auth {
namespace {

Secret secret(const std::string& text) {
  Secret value;
  EXPECT_TRUE(value.append(text));
  return value;
}

std::string testPassword() {
  const char* password = g_getenv("VEYRUNE_TEST_PASSWORD");
  EXPECT_NE(password, nullptr) << "Build/test.sh sets VEYRUNE_TEST_PASSWORD";
  return password ? password : "";
}

TEST(Secret, WipesTheSourceOfAMoveAndRefusesWhatDoesNotFit) {
  Secret first = secret("hunter2");
  Secret second = std::move(first);
  EXPECT_EQ(second.view(), "hunter2");
  // NOLINTNEXTLINE(bugprone-use-after-move): the source is wiped, not invalid
  for (std::size_t i = 0; i < 7; ++i) {
    EXPECT_EQ(first.data()[i], '\0');
  }
  EXPECT_TRUE(first.empty());
  EXPECT_FALSE(second.append(std::string(600, 'x')));
  EXPECT_EQ(second.view(), "hunter2");
}

TEST(Pam, AcceptsOnlyThePasswordOfTheUser) {
  ASSERT_NE(getuid(), 0U) << "run as the test user";
  const std::string user = currentUser();
  ASSERT_FALSE(user.empty());
  EXPECT_EQ(pamCheck(kPamService, user, secret(testPassword())), Verdict::Success);
  EXPECT_EQ(pamCheck(kPamService, user, secret("wrong")), Verdict::Rejected);
  EXPECT_EQ(pamCheck(kPamService, user, secret(testPassword() + "x")), Verdict::Rejected);
  EXPECT_EQ(pamCheck(kPamService, user, secret("")), Verdict::Rejected);
}

// Build/test.sh installs a service with a missing module.
TEST(Pam, NeverTakesABrokenServiceForSuccess) {
  EXPECT_NE(pamCheck("veyrune-broken", currentUser(), secret(testPassword())), Verdict::Success);
}

TEST(Pam, AnswersOnTheLoopFromAWorkerThread) {
  foundation::MainLoop loop;
  PamAuthenticator authenticator(loop, kPamService, currentUser());
  std::optional<Verdict> wrong;
  std::optional<Verdict> right;
  const auto done = [&] {
    if (wrong && right) {
      loop.quit();
    }
  };
  authenticator.authenticate(secret("wrong"), [&](Verdict verdict) {
    wrong = verdict;
    done();
  });
  authenticator.authenticate(secret(testPassword()), [&](Verdict verdict) {
    right = verdict;
    done();
  });
  EXPECT_FALSE(wrong || right) << "the check is not on the loop's thread";
  const auto limit = loop.after(std::chrono::seconds(30), [&loop] { loop.quit(); });
  loop.run();
  EXPECT_EQ(wrong, Verdict::Rejected);
  EXPECT_EQ(right, Verdict::Success);
}

TEST(Pam, DropsTheResultOfADestroyedAuthenticator) {
  foundation::MainLoop loop;
  bool called = false;
  {
    PamAuthenticator authenticator(loop, kPamService, currentUser());
    authenticator.authenticate(secret(testPassword()), [&](Verdict) { called = true; });
  }
  const auto limit = loop.after(std::chrono::milliseconds(100), [&loop] { loop.quit(); });
  loop.run();
  EXPECT_FALSE(called);
}

}  // namespace
}  // namespace veyrune::auth
