// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-settings [screen]: the Settings application. It reads and changes the
// system through the same services as the system's interface.
#include <glib.h>

#include <memory>
#include <string>
#include <utility>

#include "Applications/Settings/Settings.h"
#include "Applications/Shared/Application.h"
#include "Foundation/MainLoop.h"
#include "Interface/Components/Context.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Toolkit/Window.h"

namespace {

using namespace veyrune;

int run(const std::string& screen) {
  interface::Settings* settings = nullptr;
  toolkit::Window* shownWindow = nullptr;
  apps::Instance instance(
      "org.veyrune.Settings",
      [&settings](const std::string& name) {
        if (settings && !name.empty()) {
          settings->open(name);
        }
      },
      [&shownWindow](const std::string& token) {
        if (shownWindow) {
          shownWindow->activate(token);
        }
      });
  const auto forwarded = instance.forward(screen);
  if (!forwarded) {
    g_critical("%s", forwarded.error().describe().c_str());
    return 1;
  }
  if (forwarded.value()) {
    return 0;
  }

  foundation::MainLoop loop;
  services::Applications applications;
  services::Network network(loop, services::Role::Application);
  services::Audio audio(loop);
  services::Power power;
  services::Display backlight;
  services::Bluetooth bluetooth(services::Role::Application);
  services::Login login;
  services::Notifications notifications(loop, services::Role::Application);
  services::SystemSettings system;
  services::Preferences preferences(services::Preferences::userFile());
  auth::PasswordChange password;
  preferences.watch();

  auto resolver = icons::Resolver::open(icons::IconPaths::system());
  if (!resolver) {
    g_critical("%s", resolver.error().describe().c_str());
    return 1;
  }
  icons::Loader loader(loop, std::move(resolver).value());
  interface::Images images(loader);

  auto root = std::make_unique<apps::Root>(loop);
  apps::Root* view = root.get();
  interface::Context context{
      .loop = loop,
      .applications = applications,
      .network = network,
      .audio = audio,
      .power = power,
      .backlight = backlight,
      .bluetooth = bluetooth,
      .login = login,
      .notifications = notifications,
      .system = system,
      .preferences = preferences,
      .password = password,
      .dialogs = view->dialogs(),
      .images = images,
      .message = [view](const std::string& message) { view->showMessage(message); }};
  settings = &view->setContent(std::make_unique<interface::Settings>(context));

  auto window =
      toolkit::Window::open(loop, apps::appearanceFor(preferences.state().dark), std::move(root),
                            {.appId = "org.veyrune.Settings", .title = "Settings"});
  if (!window) {
    g_critical("%s", window.error().describe().c_str());
    return 1;
  }
  toolkit::Window& shown = *window.value();
  shownWindow = &shown;
  shown.setOnClose([&loop] { loop.quit(); });
  shown.setOnInsets([view](const toolkit::Insets& insets) { view->setInsets(insets); });
  // Icons are loaded for the scale and the appearance they are shown with.
  shown.setOnScale([&images, &settings](float scale) {
    images.setScale(scale);
    settings->refresh();
  });
  bool dark = preferences.state().dark;
  const services::Subscription theme = preferences.changed().connect([&shown, &preferences, &dark] {
    if (preferences.state().dark != dark) {
      dark = preferences.state().dark;
      shown.scene().setAppearance(apps::appearanceFor(dark));
    }
  });
  settings->open(screen);
  loop.run();
  shownWindow = nullptr;
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return run(argc > 1 ? argv[1] : ""); }
