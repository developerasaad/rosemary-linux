// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/IdleTimer.h"

#include <utility>

#include "ext-idle-notify-v1-client-protocol.h"

namespace veyrune::graphics {

IdleTimer::IdleTimer(ext_idle_notification_v1* notification, Callbacks callbacks)
    : notification_(notification), callbacks_(std::move(callbacks)) {
  // Each listener copies the callback and calls it last, because it may destroy
  // the timer.
  static const ext_idle_notification_v1_listener listener = {
      .idled =
          [](void* data, ext_idle_notification_v1*) {
            if (const auto callback = static_cast<IdleTimer*>(data)->callbacks_.idled) {
              callback();
            }
          },
      .resumed =
          [](void* data, ext_idle_notification_v1*) {
            if (const auto callback = static_cast<IdleTimer*>(data)->callbacks_.resumed) {
              callback();
            }
          }};
  ext_idle_notification_v1_add_listener(notification_, &listener, this);
}

IdleTimer::~IdleTimer() { ext_idle_notification_v1_destroy(notification_); }

}  // namespace veyrune::graphics
