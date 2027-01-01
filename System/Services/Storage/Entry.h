// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Files as they are shown: their names, kinds, sizes and what may be done to
// them, read through GIO. A kind is the content type of shared-mime-info: from
// the name, and from the first bytes of a file whose name does not tell it. The
// queries read the filesystem and are for worker threads.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace veyrune::services {

struct FileEntry {
  std::string uri = {};
  std::string name = {};                // for display
  std::string mime = {};                // the content type, such as image/png
  std::vector<std::string> icons = {};  // icon theme names, the best first
  bool folder = false;                  // or a link to one
  bool link = false;
  bool broken = false;  // a link to nothing
  bool hidden = false;  // as the filesystem or a .hidden file says, or a backup
  std::uint64_t size = 0;
  std::int64_t modified = 0;  // seconds since the epoch
  bool canRead = false;
  bool canWrite = false;
  bool canRename = false;
  bool canDelete = false;
  bool canTrash = false;
  std::string original = {};  // in Trash, the path it was at
  std::int64_t trashed = 0;   // in Trash, when it was put there
  bool operator==(const FileEntry&) const = default;
};

// What the properties of one file show beyond its entry.
struct FileDetails {
  FileEntry entry;
  std::string path;
  std::string owner;
  std::string group;
  std::uint32_t mode = 0;
  std::string linkTarget;
  std::int64_t accessed = 0;
  std::uint64_t freeBytes = 0;
  std::uint64_t totalBytes = 0;
  bool readOnlyStorage = false;
};

struct FolderContents {
  std::vector<FileEntry> entries;  // hidden ones too
  std::string error;               // why it cannot be listed
  bool canWrite = false;
  // The storage does not take the characters that Windows' filesystems refuse,
  // and does not tell names apart by case.
  bool windowsNames = false;
};

// The icon theme names of a file of a content type, the best first: its own, its
// generic one, and those of the broader types it is one of.
std::vector<std::string> fileIconNames(const std::string& mime);

// The content type that a name alone tells; empty if it does not.
std::string typeOfName(const std::string& name);
std::optional<FileEntry> queryEntry(const std::string& uri);
FolderContents listFolder(const std::string& uri);
std::optional<FileDetails> queryDetails(const std::string& uri);

enum class SortKey { Name, Size, Modified, Type };
struct Arrangement {
  SortKey key = SortKey::Name;
  bool ascending = true;
  bool showHidden = false;
};
// What of the entries is shown, folders first, in this order.
std::vector<FileEntry> arranged(const std::vector<FileEntry>& entries,
                                const Arrangement& arrangement);

// A size as people read it, such as "1.5 MB".
std::string formattedSize(std::uint64_t bytes);

}  // namespace veyrune::services
