// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>

#include "Services/Completion.h"
#include "Services/Signal.h"

namespace veyrune::services {

struct BluetoothState {
  bool adapter = false;  // without one the control is left out
  bool powered = false;

  bool operator==(const BluetoothState&) const = default;
};

// The power of the Bluetooth adapter, through BlueZ. With several adapters the
// first one is used.
class Bluetooth {
 public:
  Bluetooth();
  ~Bluetooth();

  // Empty while BlueZ is unavailable.
  const std::optional<BluetoothState>& state() const;
  Signal& changed();

  void setPowered(bool powered, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
