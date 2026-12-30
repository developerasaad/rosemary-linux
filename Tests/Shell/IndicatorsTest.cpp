// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the states of the services look like, and that Vetrio draws every state
// that can be asked for.
#include "Shell/Indicators.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "Icons/Resolver.h"

namespace veyrune::shell {
namespace {

using services::BatteryState;
using services::BluetoothState;
using services::ChargeState;
using services::Connectivity;
using services::NetworkState;
using services::PowerState;
using services::VolumeState;

NetworkState wifi(int strength, Connectivity connectivity) {
  NetworkState state;
  state.wifiPresent = true;
  state.wifiEnabled = true;
  state.connectivity = connectivity;
  state.networks = {{.ssid = "home", .name = "Home", .strength = strength, .active = true}};
  return state;
}

TEST(Indicators, ShowWifiByItsSignalAndConnectivity) {
  EXPECT_EQ(wifiIndicator(wifi(90, Connectivity::Connected))->state, "full");
  EXPECT_EQ(wifiIndicator(wifi(50, Connectivity::Connected))->state, "medium");
  EXPECT_EQ(wifiIndicator(wifi(10, Connectivity::Connected))->state, "low");
  EXPECT_EQ(wifiIndicator(wifi(90, Connectivity::Limited))->state, "limited");
  EXPECT_EQ(wifiIndicator(wifi(10, Connectivity::Limited))->state, "limited-low");
  NetworkState state = wifi(90, Connectivity::Connected);
  state.networks[0].active = false;
  EXPECT_EQ(wifiIndicator(state)->state, "disconnected");
  state.networks[0].connecting = true;
  EXPECT_EQ(wifiIndicator(state)->state, "connecting");
  state.wifiEnabled = false;
  EXPECT_EQ(wifiIndicator(state)->state, "off");
  state.wifiPresent = false;
  EXPECT_FALSE(wifiIndicator(state)) << "left out without Wi-Fi";
}

TEST(Indicators, ShowUnavailableServicesAndLeaveOutMissingHardware) {
  EXPECT_FALSE(wifiIndicator(std::nullopt)->available);
  EXPECT_FALSE(bluetoothIndicator(std::nullopt)->available);
  EXPECT_FALSE(batteryIndicator(std::nullopt)->available);
  EXPECT_FALSE(bluetoothIndicator(BluetoothState{}));
  EXPECT_EQ(bluetoothIndicator(BluetoothState{.adapter = true, .powered = true})->state, "on");
  EXPECT_FALSE(batteryIndicator(PowerState{}));
  const PowerState half = {.battery = BatteryState{.percent = 52, .charge = ChargeState::Charging}};
  EXPECT_EQ(batteryIndicator(half)->state, "level-50-charging");
  EXPECT_EQ(batteryIndicator(half)->text, "52%");
  EXPECT_EQ(volumeState(std::nullopt), "unavailable");
  EXPECT_EQ(volumeState(VolumeState{.level = 0.5, .muted = true}), "muted");
  EXPECT_EQ(volumeState(VolumeState{.level = 0.9}), "high");
}

TEST(Indicators, UseOnlyStatesThatVetrioDraws) {
  icons::IconPaths paths;
  paths.vetrio = VEYRUNE_VETRIO_DIR;
  const auto resolver = icons::Resolver::open(paths);
  ASSERT_TRUE(resolver) << resolver.error().describe();
  const auto draws = [&resolver](const Indicator& indicator) {
    const auto found = resolver.value().resolve(
        icons::SymbolIcon{.id = indicator.symbol, .state = indicator.state});
    return found.front().origin == icons::Origin::Vetrio;
  };
  for (int percent = 0; percent <= 100; ++percent) {
    for (const ChargeState charge : {ChargeState::Unknown, ChargeState::Charging,
                                     ChargeState::Discharging, ChargeState::Full}) {
      const PowerState power = {.battery = BatteryState{.percent = percent, .charge = charge}};
      const Indicator indicator = *batteryIndicator(power);
      EXPECT_TRUE(draws(indicator)) << indicator.state;
    }
    for (const Connectivity connectivity : {Connectivity::Connected, Connectivity::Limited}) {
      const Indicator indicator = *wifiIndicator(wifi(percent, connectivity));
      EXPECT_TRUE(draws(indicator)) << indicator.state;
    }
    const std::string volume = volumeState(VolumeState{.level = percent / 100.0});
    EXPECT_TRUE(draws({.symbol = "status/volume", .state = volume, .label = ""})) << volume;
    const std::string light = brightnessState(percent);
    EXPECT_TRUE(draws({.symbol = "status/brightness", .state = light, .label = ""})) << light;
  }
  for (const Indicator& indicator :
       {*wifiIndicator(std::nullopt), *bluetoothIndicator(std::nullopt),
        *batteryIndicator(std::nullopt)}) {
    EXPECT_TRUE(draws(indicator)) << indicator.symbol;
  }
}

}  // namespace
}  // namespace veyrune::shell
