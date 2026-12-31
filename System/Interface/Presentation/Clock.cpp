// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/Clock.h"

#include <gio/gio.h>
#include <glib-unix.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <utility>

namespace veyrune::interface {

Clock::Clock(foundation::MainLoop& loop, Changed changed, const std::filesystem::path& zone)
    : changed_(std::move(changed)),
      timer_(timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK)) {
  if (timer_) {
    watch_.reset(g_unix_fd_source_new(timer_.get(), G_IO_IN));
    g_source_set_callback(
        watch_.get(), G_SOURCE_FUNC(+[](gint fd, GIOCondition, gpointer data) -> gboolean {
          // Fails with ECANCELED when the clock was set; either way it is told.
          std::uint64_t expirations = 0;
          if (read(fd, &expirations, sizeof(expirations)) < 0 && errno == EAGAIN) {
            return G_SOURCE_CONTINUE;
          }
          auto* self = static_cast<Clock*>(data);
          self->arm();
          self->tell();
          return G_SOURCE_CONTINUE;
        }),
        this, nullptr);
    g_source_attach(watch_.get(), loop.context());
    arm();
  } else {
    g_warning("cannot create a timer for the clock: %s", g_strerror(errno));
  }
  const foundation::GObjectPtr<GFile> file(g_file_new_for_path(zone.c_str()));
  const foundation::GObjectPtr<GFileMonitor> monitor(
      g_file_monitor_file(file.get(), G_FILE_MONITOR_NONE, nullptr, nullptr));
  if (monitor) {
    zoneChanged_ = foundation::SignalConnection(
        monitor.get(), "changed",
        G_CALLBACK(+[](GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer data) {
          static_cast<Clock*>(data)->tell();
        }),
        this);
  }
  tell();
}

void Clock::tell() {
  // Rereads the time zone if it changed.
  tzset();
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  if (changed_) {
    changed_(local);
  }
}

void Clock::arm() {
  itimerspec next{};
  next.it_value.tv_sec = (std::time(nullptr) / 60 + 1) * 60;
  if (timerfd_settime(timer_.get(), TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &next, nullptr) <
      0) {
    g_warning("cannot set the clock's timer: %s", g_strerror(errno));
  }
}

}  // namespace veyrune::interface
