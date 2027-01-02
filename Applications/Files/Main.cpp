// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-files [DESTINATION]: the Files application, a client of the system's
// file services. Closing it leaves the operations it started running.

#include <glib.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "Applications/Files/Files.h"
#include "Applications/Shared/Application.h"
#include "Foundation/FileSelection.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Icons/Loader.h"
#include "Interface/Toolkit/Window.h"
#include "Services/Configuration/Theme.h"
#include "Services/Storage/Paths.h"

namespace {

using namespace veyrune;

constexpr const char* kId = "org.veyrune.Files";
// The files on the clipboard as the window last saw them, read in the format
// that says whether they were cut.
void readClipboard(toolkit::Window& window, files::FilesApp& app) {
  const auto offers = [&window](const char* type) {
    for (const std::string& each : window.selectionTypes()) {
      if (each == type) {
        return true;
      }
    }
    return false;
  };
  if (offers(foundation::kCopiedFilesType)) {
    window.read(foundation::kCopiedFilesType, [&app](const std::string& text) {
      app.setClipboard(foundation::parseCopiedFiles(text));
    });
  } else if (offers(foundation::kUriListType)) {
    const bool marked = offers(foundation::kCutType);
    window.read(foundation::kUriListType, [&window, &app, marked](const std::string& list) {
      if (!marked) {
        app.setClipboard(foundation::parseUriList(list, false));
        return;
      }
      window.read(foundation::kCutType, [&app, list](const std::string& cut) {
        app.setClipboard(foundation::parseUriList(list, cut.starts_with('1')));
      });
    });
  } else {
    app.setClipboard(std::nullopt);
  }
}

int run(const std::string& argument) {
  files::FilesApp* shownApp = nullptr;
  apps::WindowPresenter* presenter = nullptr;
  apps::Instance instance(kId, [&shownApp, &presenter](const std::string& destination,
                                                       const std::string& token) {
    // Requests are taken in only once the window is there.
    if (!shownApp || !presenter) {
      return;
    }
    // Opened at once, so that a later request cannot take its place.
    shownApp->open(destination);
    presenter->present(
        [&shownApp](std::function<void()> done) { shownApp->whenReady(std::move(done)); }, token);
  });
  const auto forwarded = instance.forward(argument);
  if (!forwarded) {
    g_critical("%s", forwarded.error().describe().c_str());
    return 1;
  }
  if (forwarded.value()) {
    return 0;
  }

  foundation::MainLoop loop;
  services::Applications applications;
  services::FileOperations operations(loop);
  services::Volumes volumes(loop);
  services::Preferences preferences(services::Preferences::userFile());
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
  std::unique_ptr<toolkit::Window> window;
  const auto message = [view](const std::string& text) { view->showMessage(text); };
  files::Environment environment{
      .loop = loop,
      .applications = applications,
      .operations = operations,
      .volumes = volumes,
      .preferences = preferences,
      .images = images,
      .dialogs = view->dialogs(),
      .menus = view->menus(),
      .names = view->names(),
      .message = message,
      .setClipboard =
          [&window](const foundation::FileSelection& selection) {
            if (!window) {
              return;
            }
            std::string paths;
            for (const std::string& uri : selection.uris) {
              if (const auto path = services::pathFromUri(uri)) {
                paths += paths.empty() ? "" : "\n";
                paths += *path;
              }
            }
            window->offer({{foundation::kCopiedFilesType, foundation::copiedFilesText(selection)},
                           {foundation::kUriListType, foundation::uriListText(selection)},
                           {foundation::kCutType, selection.cut ? "1" : "0"},
                           {"text/plain;charset=utf-8", paths}});
          },
      .openWith =
          [&window, &applications, message](const std::string& entryId,
                                            const std::vector<std::string>& uris) {
            // A token, so that what opens comes to the front.
            if (window) {
              window->requestToken(
                  [&applications, message, entryId, uris](const std::string& token) {
                    applications.open(
                        entryId, uris,
                        [message](const foundation::Result<void>& result) {
                          if (!result) {
                            message(result.error().message);
                          }
                        },
                        token);
                  });
            }
          }};
  auto& app = view->setContent(std::make_unique<files::FilesApp>(
      std::move(environment), services::join(g_get_user_config_dir(), "veyrune/files.ini")));
  shownApp = &app;

  auto opened = toolkit::Window::open(loop, apps::appearanceFor(theme.dark()), std::move(root),
                                      {.appId = kId, .title = "Files"});
  if (!opened) {
    g_critical("%s", opened.error().describe().c_str());
    return 1;
  }
  window = std::move(opened).value();
  window->setOnClose([&loop] { loop.quit(); });
  window->setOnInsets([view](const toolkit::Insets& insets) { view->setInsets(insets); });
  window->setOnSelection([&window, &app] { readClipboard(*window, app); });
  apps::WindowPresenter shown(loop, *window, *view, &images, theme);
  presenter = &shown;
  app.open(argument);
  // The first frame is drawn once the place is listed.
  shown.present([&app](std::function<void()> done) { app.whenReady(std::move(done)); }, {});
  loop.run();
  shownApp = nullptr;
  presenter = nullptr;
  return 0;
}

}  // namespace

int main(int argc, char** argv) { return run(argc > 1 ? argv[1] : ""); }
