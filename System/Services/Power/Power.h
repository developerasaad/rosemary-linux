// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>

#include "Foundation/Signal.h"
#include "Services/Mapping.h"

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
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
