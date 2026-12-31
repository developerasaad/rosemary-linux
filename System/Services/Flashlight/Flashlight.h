// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The flashlight: the LED that the device names for it, lit continuously at its
// brightest, which the kernel limits to what the board allows. Read from sysfs,
// set through logind so that no privilege is needed.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct FlashlightState {
  bool on = false;
  bool operator==(const FlashlightState&) const = default;
};

class Flashlight {
 public:
  // device is the file that names the LED, as [flashlight] led=NAME, and leds
  // the LED class directory.
  explicit Flashlight(std::filesystem::path device = "/etc/veyrune/device.ini",
                      std::filesystem::path leds = "/sys/class/leds");
  // Turns a lit flashlight off, waiting briefly, as at logout.
  ~Flashlight();
  Flashlight(const Flashlight&) = delete;
  Flashlight& operator=(const Flashlight&) = delete;

  // Empty while it is being read, and without the hardware.
  const std::optional<FlashlightState>& state() const;
  Signal& changed();

  void set(bool on, Completion done);
  // The other state than the one asked for last, so that quick presses count.
  void toggle(Completion done);
  // Reads again, for changes that no file event reports, such as a removed
  // device.
  void refresh();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
