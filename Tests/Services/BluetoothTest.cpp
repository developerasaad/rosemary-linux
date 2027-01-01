// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Network/Bluetooth.h"

#include <gtest/gtest.h>

#include <memory>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

TEST(Bluetooth, TracksTheAdapterAndItsPower) {
  usePrivateBus();
  Bluetooth bluetooth;
  runFor(std::chrono::milliseconds(200));
  EXPECT_FALSE(bluetooth.state().has_value());

  auto bluez = std::make_unique<Mock>("bluez5", "org.bluez");
  // Without an adapter the control is left out.
  EXPECT_TRUE(waitFor([&] { return bluetooth.state() == BluetoothState{false, false}; }));

  bluez->call("/", "org.bluez.Mock", "AddAdapter", g_variant_new("(ss)", "hci0", "phone"));
  EXPECT_TRUE(waitFor([&] { return bluetooth.state() == BluetoothState{true, true}; }));

  Outcome off;
  bluetooth.setPowered(false, off.completion());
  // Until BlueZ answers, the state says where the radio was asked to go.
  EXPECT_EQ(bluetooth.state()->requestedPower, std::optional<bool>(false));
  EXPECT_TRUE(off.succeeded());
  EXPECT_FALSE(bluetooth.state()->requestedPower.has_value());
  EXPECT_TRUE(waitFor([&] { return bluetooth.state() == BluetoothState{true, false}; }));

  // The adapter's object disappears without notice, so changing it fails and the
  // state shown stays what it was.
  bluez->mock("/", "RemoveObject", g_variant_new("(s)", "/org/bluez/hci0"));
  int changes = 0;
  const auto subscription = bluetooth.changed().connect([&] { ++changes; });
  Outcome on;
  bluetooth.setPowered(true, on.completion());
  EXPECT_FALSE(on.failure().empty());
  EXPECT_GE(changes, 1);
  EXPECT_EQ(bluetooth.state(), (BluetoothState{true, false}));

  bluez.reset();
  EXPECT_TRUE(waitFor([&] { return !bluetooth.state(); }));
  bluez = std::make_unique<Mock>("bluez5", "org.bluez");
  EXPECT_TRUE(waitFor([&] { return bluetooth.state() == BluetoothState{false, false}; }));
}

}  // namespace
}  // namespace veyrune::services::test
