// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The trash of the freedesktop.org Trash specification: the user's own and that
// of each mounted filesystem. GLib puts files there; this reads them back.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace veyrune::services {

struct TrashedEntry {
  std::string file;          // the path in the trash's files folder
  std::string info;          // the path of its record
  std::string original;      // where it was
  std::int64_t deleted = 0;  // seconds since the epoch; 0 if not recorded
};

// The trash folders that exist now: the home trash first.
std::vector<std::string> trashFolders();
// Every entry of every trash, newest first. It reads the filesystem, so it is
// for a worker thread.
std::vector<TrashedEntry> listTrash();
// The entry of a file that lies directly in a trash's files folder.
std::optional<TrashedEntry> trashedEntry(const std::string& file);

}  // namespace veyrune::services
