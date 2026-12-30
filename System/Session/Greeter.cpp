// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Session/Greeter.h"

#include <glib.h>
#include <pwd.h>

#include <string_view>
#include <utility>

namespace veyrune::session {

std::string firstRegularUser() {
  std::string result;
  setpwent();
  while (const passwd* entry = getpwent()) {
    const std::string_view shell = entry->pw_shell ? entry->pw_shell : "";
    if (entry->pw_uid >= 1000 && entry->pw_uid < 60000 && !shell.ends_with("/nologin") &&
        !shell.ends_with("/false")) {
      result = entry->pw_name;
      break;
    }
  }
  endpwent();
  return result;
}

foundation::Result<std::unique_ptr<Greeter>> Greeter::create(foundation::MainLoop& loop,
                                                             graphics::Display& display,
                                                             Options options,
                                                             std::function<void()> started) {
  std::unique_ptr<Greeter> greeter(
      new Greeter(loop, display, std::move(options), std::move(started)));
  if (auto ready = greeter->initialize(); !ready) {
    return ready.error();
  }
  return greeter;
}

Greeter::Greeter(foundation::MainLoop& loop, graphics::Display& display, Options options,
                 std::function<void()> started)
    : loop_(loop), display_(display), options_(std::move(options)), started_(std::move(started)) {}

Greeter::~Greeter() = default;

foundation::Result<void> Greeter::initialize() {
  // logind sends no lock requests to a greeter, so the power key arrives here.
  auto surface = AccessSurface::create(loop_, display_, true,
                                       {.darkInput = [this] { wake(); },
                                        .powerKey =
                                            [this] {
                                              if (surface_->lit()) {
                                                blank();
                                              } else {
                                                wake();
                                              }
                                            }});
  if (!surface) {
    return surface.error();
  }
  surface_ = std::move(surface).value();
  AccessScreen& screen = surface_->screen();
  screen.setUserName(options_.userName);
  screen.setOnSubmit([this] { login(); });
  surface_->showClock(true);
  layer_ = display_.createLayerSurface({.name = "veyrune-greeter",
                                        .layer = graphics::Layer::Overlay,
                                        .anchor = graphics::anchor::kAll,
                                        .exclusiveZone = -1,
                                        .keyboard = graphics::KeyboardInteractivity::Exclusive,
                                        .opaque = true},
                                       *surface_);
  wake();
  if (!idle_) {
    return foundation::Error{"greeter", "no idle notifications"};
  }
  return {};
}

void Greeter::wake() {
  surface_->setLit(true);
  auto idle = display_.createIdleTimer(options_.idleTimeout, {.idled = [this] { blank(); }});
  if (idle) {
    idle_ = std::move(idle).value();
  }
}

void Greeter::blank() {
  surface_->screen().reset();
  surface_->setLit(false);
}

void Greeter::login() {
  AccessScreen& screen = surface_->screen();
  if (busy_) {
    return;
  }
  const std::string user = screen.userName();
  if (user.empty()) {
    screen.showMessage("Enter a user name");
    return;
  }
  busy_ = true;
  screen.setBusy(true);
  // The previous worker is done: it posted its result, which cleared busy_.
  worker_ = std::jthread([this, user, path = options_.greetdSocket, session = options_.session,
                          alive = std::weak_ptr<bool>(alive_),
                          password = screen.takePassword()]() mutable {
    LoginResult result;
    if (auto socket = connectGreetd(path)) {
      result = greetdLogin(socket.value().get(), user, password, session);
    } else {
      result.message = socket.error().describe();
    }
    password.wipe();
    loop_.post([this, alive = std::move(alive), result = std::move(result)] {
      if (!alive.expired()) {
        finished(result);
      }
    });
  });
}

void Greeter::finished(const LoginResult& result) {
  busy_ = false;
  surface_->screen().setBusy(false);
  if (result.verdict == Verdict::Success) {
    if (const auto callback = started_) {
      callback();
    }
    return;
  }
  g_message("greeter: login failed: %s", result.message.c_str());
  surface_->screen().showMessage(result.verdict == Verdict::Rejected ? "Wrong name or password"
                                                                     : "Login failed");
}

}  // namespace veyrune::session
