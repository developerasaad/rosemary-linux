// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-file-operations: the user's file operations, independent of the
// programs that ask for them. systemd starts it when its D-Bus name is first
// used, and stops it with the user's session; running transfers then pause and
// wait for the next start.

#include <gio/gio.h>
#include <glib-unix.h>
#include <glib.h>

#include <csignal>
#include <memory>

#include "Foundation/Handle.h"
#include "Foundation/MainLoop.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Scheduler.h"
#include "Services/Storage/Server.h"

namespace {

using namespace veyrune;

int run() {
  foundation::MainLoop loop;
  const std::string journals = services::join(g_get_user_state_dir(), "veyrune/file-operations");
  std::unique_ptr<services::OperationServer> server;
  services::Scheduler scheduler(loop, journals, [&server] {
    if (server) {
      server->changed();
    }
  });
  bool owned = false;
  server = std::make_unique<services::OperationServer>(
      loop, scheduler,
      [&scheduler, &owned] {
        owned = true;
        scheduler.recover();
      },
      [&loop, &owned] {
        // Losing it later is the session bus ending with the user's session.
        if (!owned) {
          g_critical("org.veyrune.FileOperations1 cannot be owned");
        }
        loop.quit();
      });
  // Staging that was out of reach is removed once its storage is back.
  const foundation::GObjectPtr<GVolumeMonitor> volumes(g_volume_monitor_get());
  g_signal_connect(volumes.get(), "mount-added",
                   G_CALLBACK(+[](GVolumeMonitor*, GMount*, gpointer data) {
                     static_cast<services::Scheduler*>(data)->retryCleanups();
                   }),
                   &scheduler);
  for (const int signal : {SIGTERM, SIGINT}) {
    g_unix_signal_add(
        signal,
        +[](gpointer data) -> gboolean {
          static_cast<foundation::MainLoop*>(data)->quit();
          return G_SOURCE_CONTINUE;
        },
        &loop);
  }
  loop.run();
  g_signal_handlers_disconnect_by_data(volumes.get(), &scheduler);
  // The server goes first, so that nothing asks the scheduler as it ends.
  server.reset();
  return owned ? 0 : 1;
}

}  // namespace

int main() { return run(); }
