// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Trash.h"

#include <dirent.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <memory>

#include "Foundation/Handle.h"
#include "Services/Storage/Mounts.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

constexpr const char* kGroup = "Trash Info";
constexpr const char* kSuffix = ".trashinfo";

struct CloseDirectory {
  void operator()(DIR* directory) const { closedir(directory); }
};

// A trash is used only while it and its parts are real folders of one
// filesystem: a link among them could lead what is done to it anywhere.
bool isTrash(const std::string& trash) {
  struct stat top{};
  if (lstat(trash.c_str(), &top) != 0 || !S_ISDIR(top.st_mode)) {
    return false;
  }
  for (const char* part : {"files", "info"}) {
    struct stat info{};
    if (lstat(join(trash, part).c_str(), &info) != 0 || !S_ISDIR(info.st_mode) ||
        info.st_dev != top.st_dev) {
      return false;
    }
  }
  return true;
}

// The folder that relative paths of a trash's records start from: the mount
// point of a filesystem's own trash.
std::string topOf(const std::string& trash) {
  const std::string parent = parentOf(trash);
  return nameOf(parent) == ".Trash" ? parentOf(parent) : parent;
}

std::optional<TrashedEntry> read(const std::string& trash, const std::string& name) {
  TrashedEntry entry{.file = join(join(trash, "files"), name),
                     .info = join(join(trash, "info"), name + kSuffix),
                     .original = {},
                     .deleted = 0};
  struct stat present{};
  if (lstat(entry.file.c_str(), &present) != 0) {
    return std::nullopt;
  }
  const foundation::Handle<GKeyFile, g_key_file_unref> record(g_key_file_new());
  if (!g_key_file_load_from_file(record.get(), entry.info.c_str(), G_KEY_FILE_NONE, nullptr)) {
    return std::nullopt;
  }
  const foundation::GCharPtr escaped(g_key_file_get_string(record.get(), kGroup, "Path", nullptr));
  if (!escaped) {
    return std::nullopt;
  }
  const foundation::GCharPtr path(g_uri_unescape_string(escaped.get(), "/"));
  if (!path || path.get()[0] == '\0') {
    return std::nullopt;
  }
  const bool home = trash == join(g_get_user_data_dir(), "Trash");
  entry.original = path.get()[0] == '/' ? std::string(path.get()) : join(topOf(trash), path.get());
  // A record that would restore outside its filesystem is not followed: only
  // the home trash may name places anywhere.
  if (entry.original.find("/../") != std::string::npos || entry.original.ends_with("/..") ||
      (!home && !isWithin(entry.original, topOf(trash)))) {
    return std::nullopt;
  }
  const foundation::GCharPtr date(
      g_key_file_get_string(record.get(), kGroup, "DeletionDate", nullptr));
  if (date) {
    const foundation::Handle<GTimeZone, g_time_zone_unref> local(g_time_zone_new_local());
    const foundation::Handle<GDateTime, g_date_time_unref> when(
        g_date_time_new_from_iso8601(date.get(), local.get()));
    if (when) {
      entry.deleted = g_date_time_to_unix(when.get());
    }
  }
  return entry;
}

}  // namespace

std::vector<std::string> trashFolders() {
  std::vector<std::string> folders;
  const std::string home = join(g_get_user_data_dir(), "Trash");
  if (isTrash(home)) {
    folders.push_back(home);
  }
  const std::string user = std::to_string(getuid());
  for (const std::string& top : dataMounts()) {
    // The shared form must be a real folder with the sticky bit.
    const std::string shared = join(top, ".Trash");
    struct stat info{};
    if (lstat(shared.c_str(), &info) == 0 && S_ISDIR(info.st_mode) &&
        (info.st_mode & S_ISVTX) != 0 && isTrash(join(shared, user))) {
      folders.push_back(join(shared, user));
    }
    const std::string own = join(top, ".Trash-" + user);
    if (isTrash(own)) {
      folders.push_back(own);
    }
  }
  std::vector<std::string> unique;
  for (std::string& folder : folders) {
    if (std::find(unique.begin(), unique.end(), folder) == unique.end()) {
      unique.push_back(std::move(folder));
    }
  }
  return unique;
}

std::vector<TrashedEntry> listTrash() {
  std::vector<TrashedEntry> entries;
  for (const std::string& trash : trashFolders()) {
    const std::unique_ptr<DIR, CloseDirectory> directory(opendir(join(trash, "files").c_str()));
    if (!directory) {
      continue;
    }
    while (const dirent* entry = readdir(directory.get())) {
      const std::string name = entry->d_name;
      if (name == "." || name == "..") {
        continue;
      }
      if (std::optional<TrashedEntry> found = read(trash, name)) {
        entries.push_back(std::move(*found));
      }
    }
  }
  std::stable_sort(
      entries.begin(), entries.end(),
      [](const TrashedEntry& a, const TrashedEntry& b) { return a.deleted > b.deleted; });
  return entries;
}

std::optional<TrashedEntry> trashedEntry(const std::string& file) {
  const std::string files = parentOf(file);
  if (nameOf(files) != "files") {
    return std::nullopt;
  }
  const std::string trash = parentOf(files);
  const std::vector<std::string> folders = trashFolders();
  if (std::find(folders.begin(), folders.end(), trash) == folders.end()) {
    return std::nullopt;
  }
  return read(trash, nameOf(file));
}

}  // namespace veyrune::services
