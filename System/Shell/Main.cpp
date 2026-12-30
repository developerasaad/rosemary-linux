// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-shell: the status bar, the gesture bar, the home screen, the switcher,
// the control center, notification banners and authentication prompts.
#include <glib-unix.h>
#include <glib.h>
#include <sys/prctl.h>

#include <csignal>
#include <memory>
#include <utility>

#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Icons/Loader.h"
#include "Icons/Resolver.h"
#include "Services/Applications.h"
#include "Services/Audio.h"
#include "Services/Bluetooth.h"
#include "Services/Display.h"
#include "Services/Login.h"
#include "Services/Network.h"
#include "Services/Notifications.h"
#include "Services/OnScreenKeyboard.h"
#include "Services/Power.h"
#include "Shell/Shell.h"

namespace veyrune::shell {
namespace {

int run() {
  // No core dump or debugger may read a password from memory.
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
  foundation::MainLoop loop;
  int status = 0;
  // A lost connection or GPU context ends the process, which systemd restarts.
  auto display = graphics::Display::connect(loop, [&loop, &status](const foundation::Error&) {
    status = 1;
    loop.quit();
  });
  if (!display) {
    g_critical("%s", display.error().describe().c_str());
    return 1;
  }
  auto resolver = icons::Resolver::open(icons::IconPaths::system());
  if (!resolver) {
    g_critical("%s", resolver.error().describe().c_str());
    return 1;
  }
  icons::Loader loader(loop, std::move(resolver).value());

  services::Applications applications;
  services::Network network(loop);
  services::Audio audio(loop);
  services::Power power;
  services::Display backlight;
  services::Bluetooth bluetooth;
  services::Login login;
  services::Notifications notifications(loop);
  services::OnScreenKeyboard keyboard;
  auto shell = Shell::create(loop, *display.value(), loader,
                             {.applications = applications,
                              .network = network,
                              .audio = audio,
                              .power = power,
                              .backlight = backlight,
                              .bluetooth = bluetooth,
                              .login = login,
                              .notifications = notifications,
                              .keyboard = keyboard});
  if (!shell) {
    g_critical("%s", shell.error().describe().c_str());
    return 1;
  }
  for (const int signal : {SIGTERM, SIGINT}) {
    g_unix_signal_add(
        signal,
        [](gpointer quit) -> gboolean {
          static_cast<foundation::MainLoop*>(quit)->quit();
          return G_SOURCE_CONTINUE;
        },
        &loop);
  }
  loop.run();
  return status;
}

}  // namespace
}  // namespace veyrune::shell

int main(int argc, char** argv) {
  if (argc > 1) {
    g_printerr("usage: %s\n", argv[0]);
    return 2;
  }
  return veyrune::shell::run();
}
