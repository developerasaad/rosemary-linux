// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Indicators.h"

#include <algorithm>
#include <utility>

namespace veyrune::interface {
namespace {

Indicator wifi(const char* state, std::string label) {
  return {.symbol = "status/wifi", .state = state, .label = std::move(label)};
}

// The state of status/battery: Vetrio names some levels instead of numbering
// them.
std::string batteryState(int percent, services::ChargeState charge) {
  if (charge == services::ChargeState::Full) {
    return "level-100-plugged-in";
  }
  const int level = (std::clamp(percent, 0, 100) + 5) / 10 * 10;
  const std::string numbered = "level-" + std::to_string(level);
  if (charge == services::ChargeState::Charging) {
    return level == 70 ? "charging" : numbered + "-charging";
  }
  switch (level) {
    case 0:
      return "empty";
    case 10:
      return "caution";
    case 20:
      return "low";
    case 50:
      return "medium";
    case 100:
      return "full";
    default:
      return numbered;
  }
}

}  // namespace

std::string signalState(int strength) {
  if (strength >= 66) {
    return "full";
  }
  return strength >= 33 ? "medium" : "low";
}

std::optional<Indicator> wifiIndicator(const std::optional<services::NetworkState>& network) {
  if (!network) {
    Indicator unavailable = wifi("off", "Network unavailable");
    unavailable.available = false;
    return unavailable;
  }
  if (!network->wifiPresent) {
    return std::nullopt;
  }
  if (!network->wifiEnabled) {
    return wifi("off", "Wi-Fi off");
  }
  for (const services::WifiNetwork& each : network->networks) {
    if (each.connecting) {
      return wifi("connecting", "Connecting to " + each.name);
    }
    if (!each.active) {
      continue;
    }
    const std::string signal = signalState(each.strength);
    const std::string strength = ", signal " + std::to_string(each.strength) + " percent";
    if (network->connectivity == services::Connectivity::Limited) {
      // The full symbol of limited connectivity has no suffix.
      const std::string state = signal == "full" ? "limited" : "limited-" + signal;
      return wifi(state.c_str(), "Wi-Fi " + each.name + ", limited" + strength);
    }
    return wifi(signal.c_str(), "Wi-Fi " + each.name + strength);
  }
  return wifi("disconnected", "Wi-Fi not connected");
}

std::optional<Indicator> bluetoothIndicator(
    const std::optional<services::BluetoothState>& bluetooth) {
  if (!bluetooth) {
    return Indicator{.symbol = "status/bluetooth",
                     .state = "unavailable",
                     .label = "Bluetooth unavailable",
                     .available = false};
  }
  if (!bluetooth->adapter) {
    return std::nullopt;
  }
  return Indicator{.symbol = "status/bluetooth",
                   .state = bluetooth->powered ? "on" : "off",
                   .label = bluetooth->powered ? "Bluetooth on" : "Bluetooth off"};
}

std::optional<Indicator> batteryIndicator(const std::optional<services::PowerState>& power) {
  if (!power) {
    return Indicator{.symbol = "status/battery",
                     .state = "unknown",
                     .label = "Battery unavailable",
                     .available = false};
  }
  if (!power->battery) {
    return std::nullopt;
  }
  const services::BatteryState& battery = *power->battery;
  const std::string percent = std::to_string(battery.percent);
  std::string label = "Battery " + percent + " percent";
  if (battery.charge == services::ChargeState::Charging) {
    label += ", charging";
  } else if (battery.charge == services::ChargeState::Full) {
    label += ", charged";
  }
  return Indicator{.symbol = "status/battery",
                   .state = batteryState(battery.percent, battery.charge),
                   .label = std::move(label),
                   .text = percent + "%"};
}

std::string volumeState(const std::optional<services::VolumeState>& volume) {
  if (!volume) {
    return "unavailable";
  }
  if (volume->muted) {
    return "muted";
  }
  if (volume->level <= 0) {
    return "zero";
  }
  if (volume->level < 0.34) {
    return "low";
  }
  return volume->level < 0.67 ? "medium" : "high";
}

std::string brightnessState(int percent) {
  if (percent < 34) {
    return "low";
  }
  return percent < 67 ? "medium" : "high";
}

}  // namespace veyrune::interface
