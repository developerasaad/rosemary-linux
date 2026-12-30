// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>

struct ext_idle_notification_v1;

namespace veyrune::graphics {

// Reports when the user has been idle for a time, through ext-idle-notify-v1.
// The compositor counts from the creation of the timer and from every input, and
// respects idle inhibitors, such as that of a playing video. Destroy it before
// the Display that created it.
class IdleTimer {
 public:
  // Both callbacks may destroy the timer.
  struct Callbacks {
    std::function<void()> idled = {};
    std::function<void()> resumed = {};
  };

  IdleTimer(const IdleTimer&) = delete;
  IdleTimer& operator=(const IdleTimer&) = delete;
  ~IdleTimer();

 private:
  friend class Display;

  IdleTimer(ext_idle_notification_v1* notification, Callbacks callbacks);

  ext_idle_notification_v1* notification_;
  Callbacks callbacks_;
};

}  // namespace veyrune::graphics
