// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct BrightnessState {
  int percent = 0;

  bool operator==(const BrightnessState&) const = default;
};

// The display backlight: read from sysfs, set through logind so that no
// privilege is needed.
class Display {
 public:
  explicit Display(std::filesystem::path backlights = "/sys/class/backlight");
  ~Display();

  // Empty while it is being read, and on a device without a backlight.
  const std::optional<BrightnessState>& state() const;
  Signal& changed();
  // Whether the first answer has come, whether or not the service is there;
  // changed() is emitted as it does.
  bool settled() const;

  // Never darker than kMinimumBrightnessPercent.
  void setBrightness(int percent, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
