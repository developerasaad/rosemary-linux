// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Power/Login.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <memory>
#include <string>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "org.freedesktop.login1";
constexpr const char* kPath = "/org/freedesktop/login1";
constexpr const char* kManager = "org.freedesktop.login1.Manager";

std::unique_ptr<Mock> logind() {
  auto mock = std::make_unique<Mock>("logind", kName);
  mock->mock(kPath, "AddSession", g_variant_new("(ssusb)", "c1", "seat0", 1000U, "user", TRUE));
  return mock;
}

TEST(Login, LocksPowersOffAndRestartsThroughLogind) {
  usePrivateBus();
  auto mock = logind();
  Login login("c1");
  ASSERT_TRUE(waitFor([&] { return login.state().has_value(); }));
  EXPECT_EQ(*login.state(), (LoginState{true, true, "c1", true}));

  int lockRequests = 0;
  const auto subscription = login.lockRequested().connect([&] { ++lockRequests; });
  Outcome lock;
  login.lock(lock.completion());
  EXPECT_TRUE(lock.succeeded());
  EXPECT_TRUE(waitFor([&] { return lockRequests == 1; }));

  Outcome off;
  login.powerOff(off.completion());
  EXPECT_TRUE(off.succeeded());
  EXPECT_EQ(mock->calls(kPath, "PowerOff"), 1U);

  Outcome restart;
  login.restart(restart.completion());
  EXPECT_TRUE(restart.succeeded());
  EXPECT_EQ(mock->calls(kPath, "Reboot"), 1U);

  mock->addMethod(kPath, kManager, "PowerOff", "b", "",
                  "raise dbus.exceptions.DBusException('not now')");
  Outcome refused;
  login.powerOff(refused.completion());
  EXPECT_NE(refused.failure().find("not now"), std::string::npos);

  mock.reset();
  EXPECT_TRUE(waitFor([&] { return !login.state(); }));
  Outcome unavailable;
  login.restart(unavailable.completion());
  EXPECT_FALSE(unavailable.failure().empty());

  mock = logind();
  EXPECT_TRUE(waitFor([&] { return login.state() == LoginState{true, true, "c1", true}; }));
}

TEST(Login, DelaysSleepUntilReleased) {
  usePrivateBus();
  auto mock = logind();
  mock->addMethod(kPath, kManager, "Inhibit", "ssss", "h",
                  "import os\n"
                  "read, write = os.pipe()\n"
                  "ret = dbus.types.UnixFd(write)\n"
                  "os.close(write)\n"
                  "os.close(read)\n");
  Login login("c1");
  int sleeps = 0;
  const auto subscription = login.sleepRequested().connect([&] { ++sleeps; });
  login.delaySleep();
  ASSERT_TRUE(waitFor([&] { return mock->calls(kPath, "Inhibit") == 1; }));
  const auto prepare = [&](bool starting) {
    mock->mock(kPath, "EmitSignal",
               g_variant_new_parsed("('org.freedesktop.login1.Manager', 'PrepareForSleep', 'b',"
                                    " [<%b>])",
                                    starting ? TRUE : FALSE));
  };
  prepare(true);
  ASSERT_TRUE(waitFor([&] { return sleeps == 1; }));
  login.releaseSleepDelay();
  // The delay is taken again after resume.
  prepare(false);
  EXPECT_TRUE(waitFor([&] { return mock->calls(kPath, "Inhibit") == 2; }));
}

TEST(Login, FindsTheGraphicalSessionOfTheUser) {
  usePrivateBus();
  auto mock = logind();
  if (getuid() != 1000) {  // the user of the session above
    mock->mock(kPath, "AddUser",
               g_variant_new("(usb)", static_cast<guint32>(getuid()), "tester", TRUE));
  }
  // The template's own version cannot concatenate the number.
  mock->addMethod(kPath, kManager, "GetUser", "u", "o",
                  "ret = '/org/freedesktop/login1/user/' + str(args[0])");
  const std::string user = "/org/freedesktop/login1/user/" + std::to_string(getuid());
  // dbusmock's UpdateProperties cannot announce a structure; setting it can.
  mock->call(user, "org.freedesktop.DBus.Properties", "Set",
             g_variant_new_parsed("('org.freedesktop.login1.User', 'Display',"
                                  " <('c1', objectpath '/org/freedesktop/login1/session/c1')>)"));
  g_unsetenv("XDG_SESSION_ID");
  Login login;
  EXPECT_TRUE(waitFor([&] { return login.state() && login.state()->session == "c1"; }));
}

}  // namespace
}  // namespace veyrune::services::test
