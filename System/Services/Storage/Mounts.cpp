// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Mounts.h"

#include <mntent.h>
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string_view>

#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

constexpr std::array<std::string_view, 11> kDataTypes = {
    "btrfs", "exfat", "ext2", "ext3", "ext4", "f2fs", "fuseblk", "ntfs", "ntfs3", "vfat", "xfs"};

struct EndTable {
  void operator()(std::FILE* table) const { endmntent(table); }
};

}  // namespace

std::vector<std::string> dataMounts() {
  std::vector<std::string> mounts;
  const std::unique_ptr<std::FILE, EndTable> table(setmntent("/proc/self/mounts", "re"));
  if (!table) {
    return mounts;
  }
  struct mntent entry{};
  char buffer[8192];
  while (getmntent_r(table.get(), &entry, buffer, sizeof(buffer))) {
    if (std::find(kDataTypes.begin(), kDataTypes.end(), std::string_view(entry.mnt_type)) !=
        kDataTypes.end()) {
      mounts.emplace_back(entry.mnt_dir);
    }
  }
  return mounts;
}

bool isMountPoint(const std::string& path) {
  struct stat here{};
  struct stat above{};
  if (lstat(path.c_str(), &here) != 0 || !S_ISDIR(here.st_mode) ||
      lstat(parentOf(path).c_str(), &above) != 0) {
    return false;
  }
  if (here.st_dev != above.st_dev || path == "/") {
    return true;
  }
  // A bind mount of the same filesystem.
  const std::vector<std::string> mounts = dataMounts();
  return std::find(mounts.begin(), mounts.end(), path) != mounts.end();
}

}  // namespace veyrune::services
