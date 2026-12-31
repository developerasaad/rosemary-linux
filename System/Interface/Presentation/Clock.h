// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <glib.h>

#include <ctime>
#include <filesystem>
#include <functional>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Foundation/SignalConnection.h"
#include "Foundation/UniqueFd.h"

namespace veyrune::interface {

// The local time, told at once, then at each new minute, and when the clock or
// the time zone changes. A timer on the real time clock also fires on time after
// a suspend.
class Clock {
 public:
  using Changed = std::function<void(const std::tm&)>;

  // zone is the file that defines the system's time zone.
  Clock(foundation::MainLoop& loop, Changed changed,
        const std::filesystem::path& zone = "/etc/localtime");
  Clock(const Clock&) = delete;
  Clock& operator=(const Clock&) = delete;

 private:
  void tell();
  // Sets the timer to the next minute.
  void arm();

  Changed changed_;
  foundation::UniqueFd timer_;
  foundation::Source watch_;  // of timer_
  foundation::SignalConnection zoneChanged_;
};

}  // namespace veyrune::interface
