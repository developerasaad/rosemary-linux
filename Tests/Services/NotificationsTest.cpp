// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Notifications/Notifications.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Bus.h"
#include "Foundation/MainLoop.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "org.freedesktop.Notifications";
constexpr const char* kPath = "/org/freedesktop/Notifications";

// A client of the server, on the same connection and loop. It records the signals.
class Client {
 public:
  Client() : bus_(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
    subscription_ = g_dbus_connection_signal_subscribe(
        bus_.get(), nullptr, kName, nullptr, kPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* signal,
           GVariant* parameters, gpointer self) {
          const foundation::GCharPtr text(g_variant_print(parameters, TRUE));
          static_cast<Client*>(self)->signals.push_back(std::string(signal) + " " + text.get());
        },
        this, nullptr);
  }
  ~Client() { g_dbus_connection_signal_unsubscribe(bus_.get(), subscription_); }

  foundation::GVariantPtr call(const char* method, GVariant* parameters) {
    foundation::GVariantPtr reply;
    bool done = false;
    std::pair<foundation::GVariantPtr*, bool*> result{&reply, &done};
    g_dbus_connection_call(
        bus_.get(), kName, kPath, kName, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NONE, -1,
        nullptr,
        [](GObject* source, GAsyncResult* finished, gpointer data) {
          auto* target = static_cast<std::pair<foundation::GVariantPtr*, bool*>*>(data);
          target->first->reset(
              g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), finished, nullptr));
          *target->second = true;
        },
        &result);
    EXPECT_TRUE(waitFor([&] { return done; }));
    return reply;
  }

  // expiry and urgency are those of the specification.
  std::uint32_t notify(const char* summary, const char* body = "", std::int32_t expiry = -1,
                       guchar urgency = 1, std::uint32_t replaces = 0) {
    const char* actions[] = {"open", "Open", nullptr};
    GVariantBuilder hints;
    g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&hints, "{sv}", "urgency", g_variant_new_byte(urgency));
    g_variant_builder_add(&hints, "{sv}", "desktop-entry", g_variant_new_string("org.example"));
    const auto reply = call("Notify", g_variant_new("(susss^asa{sv}i)", "test", replaces, "icon",
                                                    summary, body, actions, &hints, expiry));
    guint32 id = 0;
    if (reply) {
      g_variant_get(reply.get(), "(u)", &id);
    }
    return id;
  }

  bool received(const std::string& signal) const {
    return std::ranges::find(signals, signal) != signals.end();
  }

  std::vector<std::string> signals;

 private:
  foundation::GObjectPtr<GDBusConnection> bus_;
  guint subscription_ = 0;
};

std::string closed(std::uint32_t id, int reason) {
  return "NotificationClosed (uint32 " + std::to_string(id) + ", uint32 " + std::to_string(reason) +
         ")";
}

std::size_t count(const Notifications& notifications) {
  return notifications.list() ? notifications.list()->size() : 0;
}

TEST(Notifications, KeepsSafeTextUntilClosedOrExpired) {
  usePrivateBus();
  foundation::MainLoop loop;
  Notifications notifications(loop);
  ASSERT_TRUE(waitFor([&] { return notifications.list().has_value(); }));
  Client client;

  const std::string longBody(100000, 'b');
  const std::uint32_t first = client.notify("Hello\x1b[2J\nworld", longBody.c_str(), 0);
  ASSERT_NE(first, 0U);
  ASSERT_EQ(count(notifications), 1U);
  const Notification shown = notifications.list()->front();
  EXPECT_EQ(shown.summary, "Hello [2J world");
  EXPECT_LE(shown.body.size(), 1024U);
  EXPECT_EQ(shown.desktopEntry, "org.example");
  EXPECT_EQ(shown.actions, (std::vector<NotificationAction>{{"open", "Open"}}));
  EXPECT_FALSE(shown.critical);

  EXPECT_EQ(client.notify("Replaced", "", 0, 1, first), first);
  ASSERT_EQ(count(notifications), 1U);
  EXPECT_EQ(notifications.list()->front().summary, "Replaced");

  const std::uint32_t brief = client.notify("Brief", "", 1000);
  const std::uint32_t critical = client.notify("Critical", "", 1000, 2);
  ASSERT_EQ(count(notifications), 3U);
  EXPECT_EQ(notifications.list()->front().id, critical);  // newest first
  EXPECT_TRUE(waitFor([&] { return client.received(closed(brief, 1)); }));
  EXPECT_EQ(count(notifications), 2U);

  notifications.invoke(critical, "unknown");
  EXPECT_EQ(count(notifications), 2U);
  notifications.invoke(critical, "open");
  EXPECT_TRUE(waitFor([&] { return client.received(closed(critical, 2)); }));
  EXPECT_TRUE(client.received("ActionInvoked (uint32 " + std::to_string(critical) + ", 'open')"));

  client.call("CloseNotification", g_variant_new("(u)", first));
  EXPECT_TRUE(waitFor([&] { return client.received(closed(first, 3)); }));
  EXPECT_EQ(count(notifications), 0U);

  // However many are sent, only so many are kept.
  for (int i = 0; i < 30; ++i) {
    client.notify("flood", "", 0);
  }
  EXPECT_EQ(count(notifications), 16U);
  notifications.dismiss(notifications.list()->front().id);
  EXPECT_EQ(count(notifications), 15U);
}

TEST(Notifications, KeepsWorkUnderWayUntilItsSenderClosesIt) {
  usePrivateBus();
  foundation::MainLoop loop;
  Notifications notifications(loop);
  ASSERT_TRUE(waitFor([&] { return notifications.list().has_value(); }));
  Client client;
  const char* actions[] = {"pause-all", "Pause all", nullptr};
  GVariantBuilder hints;
  g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&hints, "{sv}", "x-veyrune-ongoing", g_variant_new_boolean(TRUE));
  g_variant_builder_add(&hints, "{sv}", "value", g_variant_new_int32(40));
  const auto reply = client.call("Notify", g_variant_new("(susss^asa{sv}i)", "Files", 0U, "",
                                                         "Copying", "40%", actions, &hints, 100));
  ASSERT_TRUE(reply);
  guint32 id = 0;
  g_variant_get(reply.get(), "(u)", &id);
  EXPECT_EQ(notifications.list()->front().progress, 40);
  EXPECT_TRUE(notifications.list()->front().ongoing);
  notifications.invoke(id, "pause-all");
  EXPECT_TRUE(client.received("ActionInvoked (uint32 " + std::to_string(id) + ", 'pause-all')") ||
              waitFor([&] {
                return client.received("ActionInvoked (uint32 " + std::to_string(id) +
                                       ", 'pause-all')");
              }));
  notifications.dismiss(id);
  // It neither expires nor goes with an action or a swipe.
  runFor(std::chrono::milliseconds(300));
  EXPECT_EQ(count(notifications), 1U);
  client.call("CloseNotification", g_variant_new("(u)", id));
  EXPECT_TRUE(waitFor([&] { return count(notifications) == 0U; }));
}

TEST(Notifications, IsUnavailableWhileAnotherServerOwnsTheName) {
  usePrivateBus();
  auto other = std::make_unique<Mock>(kName, kPath, kName, G_BUS_TYPE_SESSION);
  foundation::MainLoop loop;
  Notifications notifications(loop);
  runFor(std::chrono::milliseconds(300));
  EXPECT_FALSE(notifications.list().has_value());
  other.reset();
  EXPECT_TRUE(waitFor([&] { return notifications.list().has_value(); }));
}

}  // namespace
}  // namespace veyrune::services::test
