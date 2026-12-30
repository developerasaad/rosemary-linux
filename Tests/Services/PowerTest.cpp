// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Power/Power.h"

#include <gtest/gtest.h>

#include <memory>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

constexpr const char* kName = "org.freedesktop.UPower";
constexpr const char* kDevice = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr const char* kInterface = "org.freedesktop.UPower.Device";

void setBattery(Mock& upower, const char* properties) {
  upower.update(kDevice, kInterface, properties);
}

TEST(Power, FollowsTheBatteryAndAServiceRestart) {
  usePrivateBus();
  Power power;
  runFor(std::chrono::milliseconds(200));
  EXPECT_FALSE(power.state().has_value());

  auto upower = std::make_unique<Mock>("upower", kName);
  setBattery(
      *upower,
      "{'Type': <uint32 2>, 'IsPresent': <true>, 'Percentage': <42.0>, 'State': <uint32 2>}");
  EXPECT_TRUE(waitFor([&] {
    return power.state() && power.state()->battery == BatteryState{42, ChargeState::Discharging};
  }));

  int changes = 0;
  const auto subscription = power.changed().connect([&] { ++changes; });
  setBattery(*upower, "{'State': <uint32 1>}");
  EXPECT_TRUE(waitFor([&] {
    return power.state() && power.state()->battery &&
           power.state()->battery->charge == ChargeState::Charging;
  }));
  EXPECT_GE(changes, 1);

  upower.reset();
  EXPECT_TRUE(waitFor([&] { return !power.state(); }));

  // Restarted, on a device without a battery.
  upower = std::make_unique<Mock>("upower", kName);
  EXPECT_TRUE(waitFor([&] { return power.state() && !power.state()->battery; }));
}

}  // namespace
}  // namespace veyrune::services::test
