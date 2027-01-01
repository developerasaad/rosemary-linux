// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Walking and removing directory trees. Symbolic links are never followed, so a
// walk cannot loop or leave the tree through one.

#pragma once

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Services/Storage/Progress.h"

namespace veyrune::services {

enum class EntryKind : char {
  Folder = 'd',
  File = 'f',
  Link = 'l',
  Other = 'o',  // a device, FIFO or socket
};

struct TreeEntry {
  std::string relative;  // from the root; empty for the root itself
  EntryKind kind = EntryKind::File;
  std::uint64_t size = 0;
  std::int64_t modifiedSeconds = 0;
  std::int64_t modifiedNanoseconds = 0;
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  std::uint32_t mode = 0;
  std::uint32_t links = 1;
};

// A walk larger than this is refused rather than held in memory.
inline constexpr std::size_t kMaximumEntries = 1'000'000;

// Appends the root and everything below it, folders before their contents.
// Returns 0, or the errno of the first folder that could not be read, or EMLINK
// for a tree that is too large, or EINTR when asked to stop. Folders that could
// not be read are appended to unreadable and left out.
int walkTree(const std::string& root, const TransferControl& control, std::vector<TreeEntry>& found,
             std::vector<std::string>& unreadable);

// Removes a file, link or whole folder, without following links or entering a
// mounted filesystem. removed is called for each entry gone. Returns 0, EINTR
// when asked to stop, or the first error; the rest is removed all the same.
int removeTree(const std::string& path, const TransferControl& control,
               const std::function<void()>& removed);

}  // namespace veyrune::services
