// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-session: the lock screen, idle and power key of a session, or with
// --greeter the login screen that greetd runs.
#include <glib-unix.h>
#include <glib.h>
#include <sys/prctl.h>
#include <wayland-client.h>

#include <csignal>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#include "Foundation/MainLoop.h"
#include "Graphics/Display.h"
#include "Services/Login.h"
#include "Session/Config.h"
#include "Session/Greeter.h"
#include "Session/LockService.h"
#include "Session/Pam.h"

namespace veyrune::session {
namespace {

constexpr const char* kConfig = "/etc/veyrune/session.ini";
// Without a compositor there is nothing to lock, and systemd does not restart the
// service (RestartPreventExitStatus).
constexpr int kNoCompositor = 69;

// Runs until the compositor is lost or SIGTERM or SIGINT asks to stop. Stopping
// leaves a locked session locked.
struct Application {
  foundation::MainLoop loop;
  int status = 0;

  std::unique_ptr<graphics::Display> connect() {
    auto display = graphics::Display::connect(loop, [this](const foundation::Error&) {
      status = 1;
      loop.quit();
    });
    if (!display) {
      g_critical("%s", display.error().describe().c_str());
      return nullptr;
    }
    return std::move(display).value();
  }

  void quitOnSignals() {
    for (const int signal : {SIGTERM, SIGINT}) {
      g_unix_signal_add(
          signal,
          [](gpointer self) -> gboolean {
            static_cast<Application*>(self)->loop.quit();
            return G_SOURCE_CONTINUE;
          },
          this);
    }
  }
};

int lockScreen(Application& application) {
  const char* runtime = g_getenv("XDG_RUNTIME_DIR");
  const std::string user = currentUser();
  if (!runtime || user.empty()) {
    g_critical("no XDG_RUNTIME_DIR or user name");
    return 1;
  }
  const std::unique_ptr<graphics::Display> display = application.connect();
  if (!display) {
    return 1;
  }
  PamAuthenticator authenticator(application.loop, kPamService, user);
  auto service =
      LockService::create(application.loop, *display, authenticator,
                          {.marker = std::filesystem::path(runtime) / "veyrune" / "session-locked",
                           .idleTimeout = loadConfig(kConfig).idleTimeout});
  if (!service) {
    g_critical("%s", service.error().describe().c_str());
    return 1;
  }
  LockService& lock = *service.value();

  services::Login login;
  login.delaySleep();
  const auto lockRequested = login.lockRequested().connect([&lock] { lock.lockSignal(); });
  const auto sleepRequested = login.sleepRequested().connect(
      [&lock, &login] { lock.sleep([&login] { login.releaseSleepDelay(); }); });

  application.quitOnSignals();
  application.loop.run();
  return application.status;
}

int greeter(Application& application) {
  const char* socket = g_getenv("GREETD_SOCK");
  if (!socket) {
    g_critical("GREETD_SOCK is not set; greetd runs the greeter");
    return 1;
  }
  const std::unique_ptr<graphics::Display> display = application.connect();
  if (!display) {
    return 1;
  }
  auto screen = Greeter::create(
      application.loop, *display,
      {.greetdSocket = socket,
       .userName = firstRegularUser(),
       .session = {.command = {VEYRUNE_LIBEXEC_DIR "/veyrune-session-start"},
                   .environment = {"XDG_SESSION_TYPE=wayland", "XDG_SESSION_DESKTOP=veyrune",
                                   "XDG_CURRENT_DESKTOP=Veyrune"}},
       .idleTimeout = loadConfig(kConfig).idleTimeout},
      [&application] { application.loop.quit(); });
  if (!screen) {
    g_critical("%s", screen.error().describe().c_str());
    return 1;
  }
  application.quitOnSignals();
  application.loop.run();
  return application.status;
}

int run(int argc, char** argv) {
  const bool greet = argc == 2 && std::strcmp(argv[1], "--greeter") == 0;
  if (argc > 1 && !greet) {
    g_printerr("usage: veyrune-session [--greeter]\n");
    return 2;
  }
  // No core dump or debugger may read a password from memory.
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);

  wl_display* probe = wl_display_connect(nullptr);
  if (!probe) {
    g_critical("no compositor to connect to");
    return kNoCompositor;
  }
  wl_display_disconnect(probe);

  Application application;
  return greet ? greeter(application) : lockScreen(application);
}

}  // namespace
}  // namespace veyrune::session

int main(int argc, char** argv) { return veyrune::session::run(argc, argv); }
