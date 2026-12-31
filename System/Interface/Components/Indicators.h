// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the states of the services look like: the Vetrio symbol and its state,
// and what it says. No I/O, so that it can be tested alone.
#pragma once

#include <optional>
#include <string>

#include "Services/Audio/Audio.h"
#include "Services/Network/Bluetooth.h"
#include "Services/Network/Network.h"
#include "Services/Power/Power.h"

namespace veyrune::interface {

struct Indicator {
  std::string symbol;     // such as status/wifi
  std::string state;      // a state of that symbol
  std::string label;      // for the accessibility tree
  std::string text = {};  // shown beside the symbol
  bool available = true;  // false while the service does not answer
  bool operator==(const Indicator&) const = default;
};

// Empty where the hardware is absent, so that the indicator is left out.
std::optional<Indicator> wifiIndicator(const std::optional<services::NetworkState>& network);
std::optional<Indicator> bluetoothIndicator(
    const std::optional<services::BluetoothState>& bluetooth);
std::optional<Indicator> batteryIndicator(const std::optional<services::PowerState>& power);

// The state of status/wifi for a signal strength from 0 to 100.
std::string signalState(int strength);
// The state of status/volume.
std::string volumeState(const std::optional<services::VolumeState>& volume);
// The state of status/brightness for a percentage.
std::string brightnessState(int percent);

}  // namespace veyrune::interface
