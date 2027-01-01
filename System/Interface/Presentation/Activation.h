// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one way the system opens an application, for home, Settings shortcuts and
// every other path: a window that is open comes to the front, a launch that is
// under way is left to finish, and only otherwise is the program started, with an
// activation token.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Foundation/Gio.h"
#include "Foundation/MainLoop.h"
#include "Interface/Presentation/CompositorLink.h"
#include "Services/Applications/Applications.h"

namespace veyrune::interface {

class Activation {
 public:
  // message shows why something could not be opened.
  Activation(foundation::MainLoop& loop, CompositorLink& link, services::Applications& applications,
             std::string settingsProgram, std::function<void(const std::string&)> message);

  // Opens the application of a desktop entry id.
  void open(const std::string& entryId);
  // Opens files or folders with the application of a desktop entry id.
  void openFiles(const std::string& entryId, const std::vector<std::string>& uris);
  // Opens Settings at a screen, or its first one for an empty name.
  void openSettings(const std::string& screen);
  // The compositor's window list changed.
  void windowsChanged();
  void launchFailed(const std::string& appId);

 private:
  // The window of an application id or startup class, if it has one.
  const ApplicationWindow* window(const std::string& appId, const std::string& startupClass) const;
  std::string startupClassOf(const std::string& entryId) const;
  // True while a launch of the application waits for its window.
  bool pending(const std::string& appId) const { return pending_.contains(appId); }
  void begin(const std::string& appId, const std::string& startupClass,
             std::function<void(const std::string& token)> start);
  services::Completion report(const std::string& appId);
  void sendToSettings(const std::string& screen);

  foundation::MainLoop& loop_;
  CompositorLink& link_;
  services::Applications& applications_;
  std::string settingsProgram_;
  std::function<void(const std::string&)> message_;
  struct Pending {
    std::string startupClass;
    foundation::Source timeout;
  };
  std::map<std::string, Pending> pending_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::interface
