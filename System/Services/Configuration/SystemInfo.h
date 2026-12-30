// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Facts about the running system, read from standard Linux files. Nothing here
// changes; callers read it when they show it.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace veyrune::services {

struct Fact {
  std::string name;
  std::string value;
};

// Model, operating system, kernel, processor, memory, storage and uptime.
std::vector<Fact> aboutSystem();

struct BatteryDetails {
  std::string status;                 // as the kernel reports it
  std::string health;                 // empty if unknown
  std::string technology;             // empty if unknown
  std::optional<double> temperature;  // in degrees Celsius
  std::optional<double> voltage;      // in volts
  std::optional<double> current;      // in amperes
};

// Of the first battery in /sys/class/power_supply.
std::optional<BatteryDetails> batteryDetails();

}  // namespace veyrune::services
