// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Tree.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <memory>
#include <utility>

#include "Foundation/UniqueFd.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

struct CloseDirectory {
  void operator()(DIR* directory) const { closedir(directory); }
};
using Directory = std::unique_ptr<DIR, CloseDirectory>;

// The names in an open folder, without "." and "..". Takes over the descriptor.
bool names(foundation::UniqueFd folder, std::vector<std::string>& found) {
  Directory directory(fdopendir(folder.get()));
  if (!directory) {
    return false;
  }
  static_cast<void>(folder.release());  // now the directory's
  errno = 0;
  while (const dirent* entry = readdir(directory.get())) {
    const std::string name = entry->d_name;
    if (name != "." && name != "..") {
      found.push_back(name);
    }
    errno = 0;
  }
  return errno == 0;
}

foundation::UniqueFd openFolder(int at, const char* name) {
  return foundation::UniqueFd(openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
}

TreeEntry entryOf(std::string relative, const struct stat& info) {
  TreeEntry entry;
  entry.relative = std::move(relative);
  entry.kind = S_ISDIR(info.st_mode)   ? EntryKind::Folder
               : S_ISREG(info.st_mode) ? EntryKind::File
               : S_ISLNK(info.st_mode) ? EntryKind::Link
                                       : EntryKind::Other;
  entry.size = entry.kind == EntryKind::File ? static_cast<std::uint64_t>(info.st_size) : 0;
  entry.modifiedSeconds = info.st_mtim.tv_sec;
  entry.modifiedNanoseconds = info.st_mtim.tv_nsec;
  entry.device = static_cast<std::uint64_t>(info.st_dev);
  entry.inode = static_cast<std::uint64_t>(info.st_ino);
  entry.mode = info.st_mode & 07777;
  entry.links = static_cast<std::uint32_t>(info.st_nlink);
  return entry;
}

// Removes what name refers to in the folder at; device is that of the tree.
int removeEntry(int at, const char* name, dev_t device, const TransferControl& control,
                const std::function<void()>& removed) {
  if (control.stopRequested()) {
    return EINTR;
  }
  struct stat info{};
  if (fstatat(at, name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
    return errno == ENOENT ? 0 : errno;
  }
  if (!S_ISDIR(info.st_mode)) {
    if (unlinkat(at, name, 0) != 0) {
      return errno == ENOENT ? 0 : errno;
    }
    removed();
    return 0;
  }
  // Another filesystem mounted inside is not part of the tree.
  if (info.st_dev != device) {
    return EBUSY;
  }
  foundation::UniqueFd folder = openFolder(at, name);
  if (!folder) {
    return errno;
  }
  foundation::UniqueFd listing(fcntl(folder.get(), F_DUPFD_CLOEXEC, 0));
  std::vector<std::string> children;
  if (!listing || !names(std::move(listing), children)) {
    return errno;
  }
  int first = 0;
  for (const std::string& child : children) {
    const int error = removeEntry(folder.get(), child.c_str(), device, control, removed);
    if (error == EINTR) {
      return error;
    }
    if (first == 0) {
      first = error;
    }
  }
  if (unlinkat(at, name, AT_REMOVEDIR) != 0) {
    return first != 0 ? first : errno;
  }
  removed();
  return first;
}

}  // namespace

int walkTree(const std::string& root, const TransferControl& control, std::vector<TreeEntry>& found,
             std::vector<std::string>& unreadable) {
  struct stat info{};
  if (lstat(root.c_str(), &info) != 0) {
    return errno;
  }
  found.push_back(entryOf({}, info));
  if (!S_ISDIR(info.st_mode)) {
    return 0;
  }
  // Breadth first, so that folders are listed before what they hold.
  std::vector<std::string> pending = {std::string()};
  for (std::size_t next = 0; next < pending.size(); ++next) {
    if (control.stopRequested()) {
      return EINTR;
    }
    const std::string relative = pending[next];
    const std::string path = relative.empty() ? root : join(root, relative);
    std::vector<std::string> children;
    foundation::UniqueFd folder = openFolder(AT_FDCWD, path.c_str());
    const int descriptor = folder.get();
    foundation::UniqueFd listing(folder ? fcntl(descriptor, F_DUPFD_CLOEXEC, 0) : -1);
    if (!folder || !listing || !names(std::move(listing), children)) {
      unreadable.push_back(path);
      continue;
    }
    for (const std::string& name : children) {
      struct stat child{};
      if (fstatat(folder.get(), name.c_str(), &child, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno != ENOENT) {
          unreadable.push_back(join(path, name));
        }
        continue;  // gone since it was listed, or reported
      }
      if (found.size() >= kMaximumEntries) {
        return EMLINK;
      }
      found.push_back(entryOf(relative.empty() ? name : join(relative, name), child));
      if (S_ISDIR(child.st_mode)) {
        pending.push_back(found.back().relative);
      }
    }
  }
  return 0;
}

int removeTree(const std::string& path, const TransferControl& control,
               const std::function<void()>& removed) {
  const std::string name = nameOf(path);
  const foundation::UniqueFd parent = openFolder(AT_FDCWD, parentOf(path).c_str());
  if (!parent) {
    return errno == ENOENT ? 0 : errno;
  }
  struct stat info{};
  if (fstatat(parent.get(), name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
    return errno == ENOENT ? 0 : errno;
  }
  return removeEntry(parent.get(), name.c_str(), info.st_dev, control, removed);
}

}  // namespace veyrune::services
