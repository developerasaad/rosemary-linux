// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The user's places, as the XDG user directories configure them, and the files
// used recently, as the freedesktop.org record of them has it.

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Services/Storage/Entry.h"

namespace veyrune::services {

struct Place {
  std::string name;
  std::string uri;
  std::string icon;  // an icon theme name
  bool operator==(const Place&) const = default;
};

// The home folder and the configured user directories that exist.
std::vector<Place> userPlaces();

// The folder shown on the home screen, the XDG desktop directory; nothing when
// it is turned off or is the whole home folder.
std::optional<std::string> homeScreenFolder();

// The record of recently used files.
std::string recentRecord();
// The recorded files that still exist, newest first. For a worker thread.
std::vector<FileEntry> recentFiles();
// Records that application opened a file. It writes the record, so it is for a
// worker thread.
void recordRecent(const std::string& uri, const std::string& mime, const std::string& application);

}  // namespace veyrune::services
