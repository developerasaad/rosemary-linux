// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-terminal: the Terminal application. The shell runs in a process of its
// own, as the user.
#include <glib.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Applications/Shared/Application.h"
#include "Applications/Terminal/TerminalView.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Window.h"
#include "Services/Configuration/Theme.h"

namespace {

using namespace veyrune;

int run() {
  toolkit::Window* shown = nullptr;
  // Terminal has no destinations: a request only brings it to the front.
  apps::Instance instance("org.veyrune.Terminal",
                          [&shown](const std::string&, const std::string& token) {
                            if (shown) {
                              shown->activate(token);
                            }
                          });
  const auto forwarded = instance.forward({});
  if (!forwarded) {
    g_critical("%s", forwarded.error().describe().c_str());
    return 1;
  }
  if (forwarded.value()) {
    return 0;
  }

  foundation::MainLoop loop;
  services::SystemTheme theme;
  theme.watch();

  std::unique_ptr<toolkit::Window> window;
  auto root = std::make_unique<apps::Root>(loop);
  apps::Root* view = root.get();
  view->setContent(std::make_unique<interface::TerminalView>(
      loop,
      interface::TerminalView::Clipboard{.copy =
                                             [&window](std::string text) {
                                               if (window) {
                                                 window->copy(std::move(text));
                                               }
                                             },
                                         .paste =
                                             [&window](std::function<void(std::string)> done) {
                                               if (window) {
                                                 window->paste(std::move(done));
                                               }
                                             }},
      [&loop] { loop.quit(); }));
  view->setBackground(interface::TerminalView::kBackground);

  auto opened = toolkit::Window::open(loop, apps::appearanceFor(theme.dark()), std::move(root),
                                      {.appId = "org.veyrune.Terminal", .title = "Terminal"});
  if (!opened) {
    g_critical("%s", opened.error().describe().c_str());
    return 1;
  }
  window = std::move(opened).value();
  shown = window.get();
  window->setOnInsets([view](const toolkit::Insets& insets) { view->setInsets(insets); });
  window->setOnClose([&loop, view] {
    view->dialogs().show({.title = "Close Terminal?",
                          .message = "Programs running in it stop.",
                          .accept = "Close",
                          .accepted = [&loop](const auto&) { loop.quit(); },
                          .key = "close"});
  });
  const services::Subscription themed = theme.changed().connect(
      [&window, &theme] { window->scene().setAppearance(apps::appearanceFor(theme.dark())); });
  loop.run();
  shown = nullptr;
  return 0;
}

}  // namespace

int main() { return run(); }
