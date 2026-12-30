// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Mapping.h"

#include <NetworkManager.h>
#include <gtest/gtest.h>

#include <cmath>
#include <string>

#include "Foundation/Signal.h"
#include "Foundation/Text.h"

namespace veyrune::services {
namespace {

using namespace std::chrono_literals;

TEST(Mapping, BrightnessNeverFallsBelowTheFloor) {
  for (const std::uint32_t maximum : {1U, 7U, 255U, 2047U, 4095U, 100000U}) {
    for (int percent = -10; percent <= 110; ++percent) {
      const std::uint32_t raw = brightnessRaw(percent, maximum);
      EXPECT_GE(raw, 1U);
      EXPECT_LE(raw, maximum);
      EXPECT_GE(raw * 100ULL, maximum * static_cast<unsigned long long>(5));
    }
    EXPECT_EQ(brightnessRaw(100, maximum), maximum);
  }
  EXPECT_EQ(brightnessRaw(0, 2000), 100U);
  EXPECT_EQ(brightnessPercent(1024, 2048), 50);
  EXPECT_EQ(brightnessPercent(3000, 2048), 100);
  EXPECT_EQ(brightnessPercent(1, 0), 0);
}

TEST(Mapping, VolumeStaysBetweenSilenceAndUnamplified) {
  EXPECT_EQ(volumeValue(0.0), 0U);
  EXPECT_EQ(volumeValue(1.0), kNormalVolume);
  EXPECT_EQ(volumeValue(2.0), kNormalVolume);
  EXPECT_EQ(volumeValue(-1.0), 0U);
  EXPECT_EQ(volumeValue(std::nan("")), 0U);
  EXPECT_DOUBLE_EQ(volumeLevel(kNormalVolume / 2), 0.5);
  EXPECT_DOUBLE_EQ(volumeLevel(kNormalVolume * 2), 1.0);
}

TEST(Mapping, BatteryFollowsUPower) {
  EXPECT_EQ(chargeState(1), ChargeState::Charging);
  EXPECT_EQ(chargeState(2), ChargeState::Discharging);
  EXPECT_EQ(chargeState(4), ChargeState::Full);
  EXPECT_EQ(chargeState(0), ChargeState::Unknown);
  EXPECT_EQ(chargeState(99), ChargeState::Unknown);
  EXPECT_EQ(batteryPercent(41.6), 42);
  EXPECT_EQ(batteryPercent(-1.0), 0);
  EXPECT_EQ(batteryPercent(250.0), 100);
}

TEST(Mapping, WifiSecurityFollowsTheAccessPointFlags) {
  const auto bits = [](auto flag) { return static_cast<std::uint32_t>(flag); };
  const auto privacy = bits(NM_802_11_AP_FLAGS_PRIVACY);
  EXPECT_EQ(wifiSecurity(0, 0, 0), WifiSecurity::Open);
  EXPECT_EQ(wifiSecurity(privacy, 0, 0), WifiSecurity::Wep);
  EXPECT_EQ(wifiSecurity(privacy, 0, bits(NM_802_11_AP_SEC_KEY_MGMT_PSK)), WifiSecurity::Wpa2);
  EXPECT_EQ(wifiSecurity(privacy, 0, bits(NM_802_11_AP_SEC_KEY_MGMT_SAE)), WifiSecurity::Wpa3);
  EXPECT_EQ(wifiSecurity(privacy, 0, bits(NM_802_11_AP_SEC_KEY_MGMT_802_1X)),
            WifiSecurity::Enterprise);
  EXPECT_EQ(wifiSecurity(0, 0, bits(NM_802_11_AP_SEC_KEY_MGMT_OWE)), WifiSecurity::Open);
}

TEST(Mapping, PasswordsAreCheckedForTheSecurity) {
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Wpa2, "short"));
  EXPECT_TRUE(acceptsPassword(WifiSecurity::Wpa2, "long enough"));
  EXPECT_TRUE(acceptsPassword(WifiSecurity::Wpa2, std::string(64, 'a')));
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Wpa2, std::string(64, 'z')));
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Wpa2, "line\nbreak here"));
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Wpa2, "not text \xff\xfe here"));
  EXPECT_TRUE(acceptsPassword(WifiSecurity::Wpa3, "a"));
  EXPECT_TRUE(acceptsPassword(WifiSecurity::Wep, "abcde"));
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Wep, "abcdef"));
  EXPECT_FALSE(acceptsPassword(WifiSecurity::Open, "anything at all"));
}

TEST(Mapping, NetworksAreMergedBySsid) {
  const std::string raw = "\xff\xfe";
  const auto networks = mergeNetworks(
      {
          {.ssid = "Home", .strength = 30, .security = WifiSecurity::Wpa2},
          {.ssid = "Home", .strength = 80, .security = WifiSecurity::Wpa3},
          {.ssid = "Cafe", .strength = 50, .active = true},
          {.ssid = raw, .strength = 10},
          {.ssid = "", .strength = 99},
          {.ssid = std::string(3, '\0'), .strength = 99},
      },
      {"Home"});
  ASSERT_EQ(networks.size(), 3U);
  EXPECT_EQ(networks[0].ssid, "Cafe");  // connected first
  EXPECT_EQ(networks[1].ssid, "Home");
  EXPECT_EQ(networks[1].strength, 80);
  EXPECT_EQ(networks[1].security, WifiSecurity::Wpa3);
  EXPECT_TRUE(networks[1].known);
  // The bytes identify the network; the name is always text.
  EXPECT_EQ(networks[2].ssid, raw);
  EXPECT_EQ(networks[2].name, "\xEF\xBF\xBD\xEF\xBF\xBD");
}

TEST(Mapping, NotificationsExpireUnlessTheyMustStay) {
  EXPECT_FALSE(notificationTimeout(-1, false).has_value());
  EXPECT_FALSE(notificationTimeout(0, false).has_value());
  EXPECT_FALSE(notificationTimeout(3000, true).has_value());
  EXPECT_EQ(notificationTimeout(1, false), 1000ms);
  EXPECT_EQ(notificationTimeout(600000, false), 30000ms);
}

TEST(Mapping, ScopeNamesAreValidUnitNames) {
  EXPECT_EQ(scopeName("org.example.App.desktop", 42), "app-veyrune-org.example.App-42.scope");
  EXPECT_EQ(scopeName("a-b c/d.desktop", 7), "app-veyrune-a\\x2db\\x20c\\x2fd-7.scope");
  EXPECT_LE(scopeName(std::string(1000, '-'), 4194304).size(), 255U);
}

TEST(Text, OutsideTextBecomesSafeToShow) {
  EXPECT_EQ(displayText("plain", 16), "plain");
  EXPECT_EQ(displayText("a\tb\x1b[31mc\nd", 32), "a b [31mc d");
  EXPECT_EQ(displayText("a\nb", 32, Newlines::Keep), "a\nb");
  // Right-to-left override.
  EXPECT_EQ(displayText("abc\xE2\x80\xAE"
                        "fdp.exe",
                        32),
            "abcfdp.exe");
  // Never cut inside a character.
  EXPECT_EQ(displayText("\xC3\xA9\xC3\xA9\xC3\xA9", 5), "\xC3\xA9\xC3\xA9");
  EXPECT_EQ(displayText(std::string(100000, 'x'), 8), "xxxxxxxx");
  EXPECT_EQ(displayText(std::string("a\0b", 3), 8),
            "a\xEF\xBF\xBD"
            "b");
}

TEST(Signal, ListenersMayUnsubscribeWhileNotified) {
  Signal signal;
  int first = 0;
  int second = 0;
  Subscription later;
  const Subscription earlier = signal.connect([&] {
    ++first;
    later.reset();
  });
  later = signal.connect([&] { ++second; });
  signal.emit();
  signal.emit();
  EXPECT_EQ(first, 2);
  EXPECT_EQ(second, 0);
}

}  // namespace
}  // namespace veyrune::services
