// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>

#include "Services/Mapping.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct BatteryState {
  int percent = 0;
  ChargeState charge = ChargeState::Unknown;

  bool operator==(const BatteryState&) const = default;
};

struct PowerState {
  std::optional<BatteryState> battery;  // empty on a device without a battery

  bool operator==(const PowerState&) const = default;
};

// The battery, from UPower's composite display device.
class Power {
 public:
  Power();
  ~Power();

  // Empty while UPower is unavailable.
  const std::optional<PowerState>& state() const;
  Signal& changed();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
