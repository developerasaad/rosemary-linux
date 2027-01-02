// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one way the system opens an application, for home, Settings shortcuts,
// notifications and every other path: a window that is open comes to the front, a
// launch that is under way is left to finish, and only otherwise is the program
// started, with an activation token. A destination for one of Veyrune's
// applications goes to its running instance, which shows it before it comes to
// the front, or starts it there.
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

  // Opens the application of a desktop entry id, or what a launcher shows.
  void open(const std::string& entryId);
  // Opens files or folders with the application of a desktop entry id.
  void openFiles(const std::string& entryId, const std::vector<std::string>& uris);
  // Shows a destination in one of Veyrune's applications. launcher is the entry
  // on home that was used, where that is not the application's own.
  void present(const std::string& entryId, const std::string& destination,
               const std::string& launcher = {});
  // Opens Settings at a screen, or as it was for an empty name.
  void openSettings(const std::string& screen);

  // The compositor's window list changed.
  void windowsChanged();
  void launchFailed(const std::string& appId);

 private:
  // The window of an application id or startup class, if it has one.
  const ApplicationWindow* window(const std::string& appId, const std::string& startupClass) const;
  const services::ApplicationEntry* entry(const std::string& entryId) const;
  std::string startupClassOf(const std::string& entryId) const;
  // True while a launch of the application waits for its window.
  bool pending(const std::string& appId) const { return pending_.contains(appId); }
  void begin(const std::string& appId, const std::string& startupClass, const std::string& launcher,
             std::function<void(const std::string& token)> start);
  void remind(const std::string& appId, const std::string& startupClass,
              const std::string& launcher);
  services::Completion report(const std::string& appId);
  // Asks the running application to show a destination and come to the front.
  void deliver(const std::string& appId, const std::string& destination, const std::string& token);

  foundation::MainLoop& loop_;
  CompositorLink& link_;
  services::Applications& applications_;
  std::string settingsProgram_;
  std::function<void(const std::string&)> message_;
  struct Pending {
    std::string startupClass;
    std::string destination;  // asked for while it started, given once it runs
    foundation::Source timeout;
  };
  std::map<std::string, Pending> pending_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::interface
