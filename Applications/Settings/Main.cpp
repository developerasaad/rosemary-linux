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
  apps::WindowPresenter* presenter = nullptr;
  apps::Instance instance("org.veyrune.Settings", [&settings, &presenter](
                                                      const std::string& name,
                                                      const std::string& token) {
    // Requests are taken in only once the window is there.
    if (!settings || !presenter) {
      return;
    }
    // Opened at once, so that a later request cannot take its place.
    settings->open(name);
    presenter->present(
        [&settings](std::function<void()> done) { settings->whenReady(std::move(done)); }, token);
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
  services::SystemTheme theme;
  theme.watch();

  auto resolver = icons::Resolver::open(icons::IconPaths::system());
  if (!resolver) {
    g_critical("%s", resolver.error().describe().c_str());
    return 1;
  }
  icons::Loader loader(loop, std::move(resolver).value());
  interface::Images images(loader);

  auto root = std::make_unique<apps::Root>(loop);
  apps::Root* view = root.get();
  view->menus().setImages(images);
  // Its screens reach behind the system bars and keep clear of them themselves.
  view->setEdgeToEdge();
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
      .theme = theme,
      .password = password,
      .dialogs = view->dialogs(),
      .menus = view->menus(),
      .images = images,
      .message = [view](const std::string& message) { view->showMessage(message); }};
  settings = &view->setContent(std::make_unique<interface::Settings>(context));

  auto window = toolkit::Window::open(loop, apps::appearanceFor(theme.dark()), std::move(root),
                                      {.appId = "org.veyrune.Settings", .title = "Settings"});
  if (!window) {
    g_critical("%s", window.error().describe().c_str());
    return 1;
  }
  toolkit::Window& shown = *window.value();
  shown.setOnClose([&loop] { loop.quit(); });
  shown.setOnInsets([view](const toolkit::Insets& insets) { view->setInsets(insets); });
  apps::WindowPresenter front(loop, shown, *view, &images, theme);
  presenter = &front;
  settings->open(screen);
  // The first frame is drawn once the services have answered.
  front.present([&settings](std::function<void()> done) { settings->whenReady(std::move(done)); },
                {});
  loop.run();
  settings = nullptr;
  presenter = nullptr;
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return run(argc > 1 ? argv[1] : ""); }
