// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Network/Network.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "Bus.h"
#include "Foundation/MainLoop.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "org.freedesktop.NetworkManager";
constexpr const char* kMain = "/org/freedesktop";
constexpr const char* kManager = "/org/freedesktop/NetworkManager";
constexpr const char* kManagerInterface = "org.freedesktop.NetworkManager";
constexpr const char* kDevice = "/org/freedesktop/NetworkManager/Devices/wlan0";
constexpr const char* kAgentManager = "/org/freedesktop/NetworkManager/AgentManager";
constexpr guint32 kPsk = 0x100;
// An object of the fake for what a test makes NetworkManager do.
constexpr const char* kTest = "/test";
constexpr const char* kTestInterface = "org.veyrune.Test";

// NetworkManager with one disconnected Wi-Fi device.
std::unique_ptr<Mock> networkManager() {
  auto mock = std::make_unique<Mock>("networkmanager", kName);
  mock->addObject(kMain, kAgentManager, "org.freedesktop.NetworkManager.AgentManager");
  for (const char* method : {"Register", "RegisterWithCapabilities", "Unregister"}) {
    const std::string name = method;
    mock->addMethod(kAgentManager, "org.freedesktop.NetworkManager.AgentManager", method,
                    name == "Register"     ? "s"
                    : name == "Unregister" ? ""
                                           : "su",
                    "", "");
  }
  mock->mock(kMain, "AddWiFiDevice", g_variant_new("(ssi)", "wlan0", "wlan0", 30));
  return mock;
}

void addAccessPoint(Mock& mock, const char* object, const char* ssid, guchar strength,
                    guint32 security) {
  mock.mock(kMain, "AddAccessPoint",
            g_variant_new("(ssssuuuyu)", kDevice, object, ssid, "00:11:22:33:44:55", 2U, 2425U,
                          5400U, strength, security));
}

const WifiNetwork* find(const Network& network, const std::string& ssid) {
  if (network.state()) {
    for (const WifiNetwork& each : network.state()->networks) {
      if (each.ssid == ssid) {
        return &each;
      }
    }
  }
  return nullptr;
}

TEST(Network, ListsNetworksAndSwitchesTheRadio) {
  usePrivateBus();
  foundation::MainLoop loop;
  Network network(loop);
  runFor(std::chrono::milliseconds(300));
  EXPECT_FALSE(network.state().has_value());

  auto mock = networkManager();
  addAccessPoint(*mock, "home1", "Home", 40, kPsk);
  addAccessPoint(*mock, "home2", "Home", 80, kPsk);
  addAccessPoint(*mock, "cafe", "Cafe", 60, 0);
  ASSERT_TRUE(waitFor([&] {
    const WifiNetwork* home = find(network, "Home");
    return home != nullptr && home->strength == 80 && find(network, "Cafe") != nullptr;
  }));
  EXPECT_TRUE(network.state()->wifiPresent);
  EXPECT_TRUE(network.state()->wifiEnabled);
  EXPECT_EQ(network.state()->connectivity, Connectivity::Connected);
  EXPECT_EQ(network.state()->networks.size(), 2U);
  EXPECT_EQ(find(network, "Home")->security, WifiSecurity::Wpa2);
  EXPECT_EQ(find(network, "Cafe")->security, WifiSecurity::Open);

  // An SSID that is not text.
  mock->update("/org/freedesktop/NetworkManager/AccessPoint/cafe",
               "org.freedesktop.NetworkManager.AccessPoint", "{'Ssid': <[byte 0xff, 0x41]>}");
  EXPECT_TRUE(waitFor([&] {
    const WifiNetwork* raw = find(network, "\xff\x41");
    return raw != nullptr && raw->name == "\xEF\xBF\xBD\x41";
  }));

  Outcome scan;
  network.scan(scan.completion());
  EXPECT_TRUE(scan.succeeded());
  mock->addMethod(kDevice, "org.freedesktop.NetworkManager.Device.Wireless", "RequestScan", "a{sv}",
                  "", "raise dbus.exceptions.DBusException('scan refused')");
  Outcome refused;
  network.scan(refused.completion());
  EXPECT_NE(refused.failure().find("scan refused"), std::string::npos);

  Outcome off;
  network.setWifiEnabled(false, off.completion());
  EXPECT_EQ(network.state()->wifiRequested, std::optional<bool>(false));
  EXPECT_TRUE(off.succeeded());
  EXPECT_FALSE(network.state()->wifiRequested.has_value());
  EXPECT_TRUE(waitFor([&] { return network.state() && !network.state()->wifiEnabled; }));

  mock.reset();
  EXPECT_TRUE(waitFor([&] { return !network.state(); }));
  mock = networkManager();
  EXPECT_TRUE(waitFor([&] {
    return network.state() && network.state()->wifiPresent && network.state()->wifiEnabled &&
           network.state()->networks.empty();
  }));
}

TEST(Network, ConnectsWithANewOrASavedProfile) {
  usePrivateBus();
  foundation::MainLoop loop;
  auto mock = networkManager();
  addAccessPoint(*mock, "home", "Home", 80, kPsk);
  Network network(loop);
  ASSERT_TRUE(waitFor([&] { return find(network, "Home") != nullptr; }));
  EXPECT_FALSE(find(network, "Home")->known);

  Outcome first;
  network.connect("Home", first.completion());
  EXPECT_EQ(first.failure(), "");
  EXPECT_EQ(mock->calls(kManager, "AddAndActivateConnection"), 1U);
  ASSERT_TRUE(waitFor([&] {
    const WifiNetwork* home = find(network, "Home");
    return home != nullptr && home->known;
  }));

  Outcome again;
  network.connect("Home", again.completion());
  EXPECT_EQ(again.failure(), "");
  EXPECT_EQ(mock->calls(kManager, "ActivateConnection"), 1U);

  mock->addMethod(kManager, kManagerInterface, "ActivateConnection", "ooo", "o",
                  "raise dbus.exceptions.DBusException('activation refused')");
  int changes = 0;
  const auto subscription = network.changed().connect([&] { ++changes; });
  Outcome refused;
  network.connect("Home", refused.completion());
  EXPECT_NE(refused.failure().find("activation refused"), std::string::npos);
  EXPECT_GE(changes, 1);

  Outcome absent;
  network.connect("Elsewhere", absent.completion());
  EXPECT_FALSE(absent.failure().empty());
}

// Makes the fake NetworkManager ask the secret agent for a Wi-Fi password, the way
// it does while connecting, and keeps the answer.
void askForPassword(Mock& mock) {
  mock.addObject(kMain, kTest, kTestInterface);
  mock.addMethod(kTest, kTestInterface, "AskForPassword", "s", "", R"(
self.answer = ''
def answered(secrets, mock=self):
    mock.answer = str(secrets['802-11-wireless-security']['psk'])
def refused(error, mock=self):
    mock.answer = error.get_dbus_name()
connection = dbus.Dictionary({
    'connection': dbus.Dictionary({'id': 'Home', 'type': '802-11-wireless',
                                   'uuid': '0ff0b7a4-0000-4000-8000-000000000001'},
                                  signature='sv'),
    '802-11-wireless': dbus.Dictionary({'ssid': dbus.ByteArray(b'Home')}, signature='sv'),
    '802-11-wireless-security': dbus.Dictionary({'key-mgmt': 'wpa-psk'}, signature='sv'),
}, signature='sa{sv}')
self.connection.call_async(args[0], '/org/freedesktop/NetworkManager/SecretAgent',
                           'org.freedesktop.NetworkManager.SecretAgent', 'GetSecrets',
                           'a{sa{sv}}osasu',
                           (connection,
                            dbus.ObjectPath('/org/freedesktop/NetworkManager/Settings/9'),
                            '802-11-wireless-security', dbus.Array([], signature='s'),
                            dbus.UInt32(1)),
                           answered, refused)
)");
  mock.addMethod(kTest, kTestInterface, "Answer", "", "s", "ret = getattr(self, 'answer', '')");
}

std::string answer(Mock& mock) {
  std::string text;
  waitFor([&] {
    const auto reply = mock.call(kTest, kTestInterface, "Answer", nullptr);
    if (reply) {
      const char* value = nullptr;
      g_variant_get(reply.get(), "(&s)", &value);
      text = value;
    }
    return !text.empty();
  });
  return text;
}

TEST(Network, AsksForThePasswordNetworkManagerNeeds) {
  usePrivateBus();
  foundation::MainLoop loop;
  auto mock = networkManager();
  askForPassword(*mock);
  Network network(loop);
  ASSERT_TRUE(waitFor([&] { return network.state().has_value(); }));
  ASSERT_TRUE(waitFor([&] { return mock->calls(kAgentManager, "RegisterWithCapabilities") > 0; }));
  GError* error = nullptr;
  const foundation::GObjectPtr<GDBusConnection> bus(
      g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error));
  const char* self = g_dbus_connection_get_unique_name(bus.get());

  mock->call(kTest, kTestInterface, "AskForPassword", g_variant_new("(s)", self));
  ASSERT_TRUE(waitFor([&] { return network.state() && network.state()->secretRequest; }));
  const SecretRequest request = *network.state()->secretRequest;
  EXPECT_EQ(request.networkName, "Home");
  EXPECT_EQ(request.security, WifiSecurity::Wpa2);
  EXPECT_FALSE(request.retry);

  EXPECT_FALSE(network.providePassword(request.id, "short"));
  EXPECT_TRUE(network.state()->secretRequest.has_value());
  EXPECT_TRUE(network.providePassword(request.id, "correct horse"));
  EXPECT_EQ(answer(*mock), "correct horse");
  EXPECT_TRUE(waitFor([&] { return !network.state()->secretRequest; }));

  mock->call(kTest, kTestInterface, "AskForPassword", g_variant_new("(s)", self));
  ASSERT_TRUE(waitFor([&] { return network.state()->secretRequest.has_value(); }));
  network.cancelPassword(network.state()->secretRequest->id);
  EXPECT_EQ(answer(*mock), "org.freedesktop.NetworkManager.SecretAgent.UserCanceled");
}

}  // namespace
}  // namespace veyrune::services::test
