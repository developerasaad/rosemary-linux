// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The agent against a fake polkit authority. The conversation with PAM is the
// real one of polkit's helper, for root, which has no password here.
#include "Services/Authentication/Authorization.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <memory>
#include <string>

#include "Bus.h"
#include "Foundation/MainLoop.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "org.freedesktop.PolicyKit1";
constexpr const char* kPath = "/org/freedesktop/PolicyKit1/Authority";
constexpr const char* kInterface = "org.freedesktop.PolicyKit1.Authority";

std::unique_ptr<Mock> polkit() {
  auto mock = std::make_unique<Mock>(kName, kPath, kInterface, G_BUS_TYPE_SYSTEM);
  mock->addMethod(kPath, kInterface, "RegisterAuthenticationAgent", "(sa{sv})ss", "", "");
  mock->addMethod(kPath, kInterface, "UnregisterAuthenticationAgent", "(sa{sv})s", "", "");
  // Asks the agent to authenticate, and keeps how that ended.
  mock->addMethod(kPath, kInterface, "Begin", "su", "", R"(
self.outcome = ''
def succeeded(me=self):
    me.outcome = 'authenticated'
def failed(error, me=self):
    me.outcome = error.get_dbus_name()
user = dbus.Dictionary({'uid': dbus.UInt32(args[1])}, signature='sv')
identity = dbus.Struct(('unix-user', user), signature='sa{sv}')
self.connection.call_async(args[0], '/org/veyrune/PolicyKit1/AuthenticationAgent',
                           'org.freedesktop.PolicyKit1.AuthenticationAgent', 'BeginAuthentication',
                           'sssa{ss}sa(sa{sv})',
                           ('org.example.test', 'Authentication is required', '',
                            dbus.Dictionary({}, signature='ss'), 'cookie-1', [identity]),
                           succeeded, failed)
)");
  mock->addMethod(kPath, kInterface, "Outcome", "", "s", "ret = getattr(self, 'outcome', '')");
  return mock;
}

std::string outcome(Mock& mock) {
  std::string text;
  waitFor([&] {
    const auto reply = mock.call(kPath, kInterface, "Outcome", nullptr);
    if (reply) {
      const char* value = nullptr;
      g_variant_get(reply.get(), "(&s)", &value);
      text = value;
    }
    return !text.empty();
  });
  return text;
}

TEST(Authorization, PresentsARequestAndAnswersPolkit) {
  usePrivateBus();
  auto mock = polkit();
  const foundation::GObjectPtr<GDBusConnection> bus(
      g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr));
  const char* self = g_dbus_connection_get_unique_name(bus.get());
  foundation::MainLoop loop;
  Authorization authorization(loop, "c1");
  ASSERT_TRUE(waitFor([&] { return authorization.state().has_value(); }));
  EXPECT_EQ(mock->calls(kPath, "RegisterAuthenticationAgent"), 1U);

  const auto asked = [&] {
    return authorization.state() && authorization.state()->request &&
           authorization.state()->request->awaitingResponse;
  };
  mock->call(kPath, kInterface, "Begin", g_variant_new("(su)", self, getuid()));
  ASSERT_TRUE(waitFor(asked));
  AuthenticationRequest request = *authorization.state()->request;
  EXPECT_EQ(request.actionId, "org.example.test");
  EXPECT_EQ(request.message, "Authentication is required");
  EXPECT_EQ(request.user, "root");
  EXPECT_FALSE(request.prompt.empty());
  EXPECT_FALSE(request.echo);

  // A wrong password is asked for again.
  authorization.respond(request.id, "wrong");
  ASSERT_TRUE(waitFor([&] { return asked() && !authorization.state()->request->error.empty(); },
                      std::chrono::seconds(30)));
  EXPECT_EQ(authorization.state()->request->id, request.id);

  authorization.cancel(request.id);
  EXPECT_NE(outcome(*mock).find("Cancelled"), std::string::npos);
  EXPECT_TRUE(waitFor([&] { return authorization.state() && !authorization.state()->request; }));

  mock.reset();
  EXPECT_TRUE(waitFor([&] { return !authorization.state(); }));
  mock = polkit();
  EXPECT_TRUE(waitFor([&] { return authorization.state().has_value(); }));
}

}  // namespace
}  // namespace veyrune::services::test
