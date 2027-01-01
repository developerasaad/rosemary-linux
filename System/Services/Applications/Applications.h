// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Completion.h"
#include "Foundation/Signal.h"

namespace veyrune::services {

struct ApplicationEntry {
  std::string id;        // the desktop file id, such as org.example.App.desktop
  std::string name;      // localized
  std::string iconName;  // the Icon key: a theme name or an absolute path
  std::string startupClass;
  // The application shows a destination it is asked for through the "present"
  // action (X-Veyrune-Present).
  bool presents = false;
  // An entry that shows a destination of another application: that
  // application's desktop file id (X-Veyrune-Application) and the destination
  // (X-Veyrune-Destination). Both empty for an application of its own.
  std::string application;
  std::string destination;

  bool operator==(const ApplicationEntry&) const = default;
};

// An application that can open a kind of file.
struct FileHandler {
  std::string id;  // of its desktop entry
  std::string name;
  std::string iconName;
  bool operator==(const FileHandler&) const = default;
};

// The installed applications that XDG Desktop Entry rules show, and launching
// them. Each runs in a systemd scope of its own, so that it survives a restart of
// the program that launched it.
class Applications {
 public:
  Applications();
  ~Applications();

  // Sorted by name. Empty until the first scan is done.
  const std::optional<std::vector<ApplicationEntry>>& entries() const;
  Signal& changed();

  // Launches the desktop entry, passing an XDG activation token when given one.
  // The message of a failure names the application.
  void launch(const std::string& id, Completion done, const std::string& token = {});
  // Launches the desktop entry with files or folders to open, given as URIs.
  void open(const std::string& id, const std::vector<std::string>& uris, Completion done,
            const std::string& token = {});
  // The applications that the MIME database associates with a content type, the
  // default first. Nothing is ever run that the type does not name.
  std::vector<FileHandler> handlersFor(const std::string& mime) const;
  std::optional<FileHandler> defaultFor(const std::string& mime) const;

  // Runs a program of the application id with arguments, in a scope like launch().
  void run(const std::string& id, const std::string& name, const std::vector<std::string>& command,
           const std::string& token, Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::services
