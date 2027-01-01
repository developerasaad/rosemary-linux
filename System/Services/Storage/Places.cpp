// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Places.h"

#include <fcntl.h>
#include <glib.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <utility>

#include "Foundation/Handle.h"
#include "Foundation/UniqueFd.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

constexpr std::size_t kRecentShown = 100;
constexpr gsize kRecentKept = 200;

using Bookmarks = foundation::Handle<GBookmarkFile, g_bookmark_file_free>;

std::string resolved(const std::string& path) {
  char real[PATH_MAX];
  return realpath(path.c_str(), real) ? std::string(real) : path;
}

bool isFolder(const std::string& path) {
  struct stat info{};
  return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

// A configured directory, unless it is the home folder, which turns it off.
std::optional<std::string> special(GUserDirectory directory) {
  const char* configured = g_get_user_special_dir(directory);
  if (!configured) {
    return std::nullopt;
  }
  std::string path = join(parentOf(configured), nameOf(configured));
  if (resolved(path) == resolved(g_get_home_dir())) {
    return std::nullopt;
  }
  return path;
}

std::int64_t usedAt(GBookmarkFile* file, const char* uri) {
  GDateTime* visited = g_bookmark_file_get_visited_date_time(file, uri, nullptr);
  GDateTime* modified = g_bookmark_file_get_modified_date_time(file, uri, nullptr);
  const std::int64_t first = visited ? g_date_time_to_unix(visited) : 0;
  const std::int64_t second = modified ? g_date_time_to_unix(modified) : 0;
  return std::max(first, second);
}

// The recorded URIs, newest first.
std::vector<std::pair<std::int64_t, std::string>> recorded(GBookmarkFile* file) {
  std::vector<std::pair<std::int64_t, std::string>> entries;
  gsize count = 0;
  gchar** uris = g_bookmark_file_get_uris(file, &count);
  for (gsize i = 0; i < count; ++i) {
    entries.emplace_back(usedAt(file, uris[i]), uris[i]);
  }
  g_strfreev(uris);
  std::stable_sort(entries.begin(), entries.end(),
                   [](const auto& a, const auto& b) { return a.first > b.first; });
  return entries;
}

}  // namespace

std::vector<Place> userPlaces() {
  std::vector<Place> places = {
      {.name = "Home", .uri = uriFromPath(g_get_home_dir()), .icon = "user-home"}};
  struct Known {
    GUserDirectory directory;
    const char* name;
    const char* icon;
  };
  const Known known[] = {
      {G_USER_DIRECTORY_DOWNLOAD, "Downloads", "folder-download"},
      {G_USER_DIRECTORY_DOCUMENTS, "Documents", "folder-documents"},
      {G_USER_DIRECTORY_PICTURES, "Pictures", "folder-pictures"},
      {G_USER_DIRECTORY_MUSIC, "Music", "folder-music"},
      {G_USER_DIRECTORY_VIDEOS, "Videos", "folder-videos"},
      {G_USER_DIRECTORY_DESKTOP, "Home screen", "user-desktop"},
  };
  for (const Known& each : known) {
    const std::optional<std::string> path = special(each.directory);
    if (path && isFolder(*path)) {
      places.push_back({.name = each.name, .uri = uriFromPath(*path), .icon = each.icon});
    }
  }
  return places;
}

std::optional<std::string> homeScreenFolder() { return special(G_USER_DIRECTORY_DESKTOP); }

std::string recentRecord() { return join(g_get_user_data_dir(), "recently-used.xbel"); }

std::vector<FileEntry> recentFiles() {
  std::vector<FileEntry> files;
  const Bookmarks bookmarks(g_bookmark_file_new());
  if (!g_bookmark_file_load_from_file(bookmarks.get(), recentRecord().c_str(), nullptr)) {
    return files;
  }
  for (const auto& [when, uri] : recorded(bookmarks.get())) {
    if (files.size() >= kRecentShown) {
      break;
    }
    if (pathFromUri(uri)) {
      std::optional<FileEntry> entry = queryEntry(uri);
      if (entry && !entry->folder) {
        entry->modified = when;
        files.push_back(std::move(*entry));
      }
    }
  }
  return files;
}

void recordRecent(const std::string& uri, const std::string& mime, const std::string& application) {
  if (!pathFromUri(uri)) {
    return;
  }
  const std::string record = recentRecord();
  g_mkdir_with_parents(parentOf(record).c_str(), S_IRWXU);
  // Held from reading to writing, so that two programs keep each other's.
  const std::string lockFile = record + ".lock";
  const foundation::UniqueFd lock(
      open(lockFile.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR));
  if (lock) {
    flock(lock.get(), LOCK_EX);
  }
  const Bookmarks bookmarks(g_bookmark_file_new());
  g_bookmark_file_load_from_file(bookmarks.get(), record.c_str(), nullptr);
  const foundation::Handle<GDateTime, g_date_time_unref> now(g_date_time_new_now_utc());
  g_bookmark_file_set_mime_type(bookmarks.get(), uri.c_str(), mime.c_str());
  g_bookmark_file_add_application(bookmarks.get(), uri.c_str(), application.c_str(), "veyrune %u");
  g_bookmark_file_set_visited_date_time(bookmarks.get(), uri.c_str(), now.get());
  g_bookmark_file_set_modified_date_time(bookmarks.get(), uri.c_str(), now.get());
  const auto entries = recorded(bookmarks.get());
  for (gsize i = kRecentKept; i < entries.size(); ++i) {
    g_bookmark_file_remove_item(bookmarks.get(), entries[i].second.c_str(), nullptr);
  }
  GError* error = nullptr;
  if (!g_bookmark_file_to_file(bookmarks.get(), record.c_str(), &error)) {
    g_warning("storage: cannot record recent files: %s", error->message);
    g_error_free(error);
  }
}

}  // namespace veyrune::services
