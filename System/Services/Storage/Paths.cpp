// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Paths.h"

#include <glib.h>
#include <sys/stat.h>

#include <climits>
#include <cstdlib>

#include "Foundation/Handle.h"
#include "Foundation/Text.h"

namespace veyrune::services {
namespace {

// Longer names are cut short where they are shown.
constexpr std::size_t kShownBytes = 512;
constexpr int kMostCopies = 100000;

std::string_view trimmed(std::string_view path) {
  while (path.size() > 1 && path.back() == '/') {
    path.remove_suffix(1);
  }
  return path;
}

bool exists(const std::string& path) {
  struct stat info{};
  return lstat(path.c_str(), &info) == 0;
}

}  // namespace

std::optional<std::string> pathFromUri(std::string_view uri) {
  if (!uri.starts_with("file:///") || uri.find('\0') != std::string_view::npos) {
    return std::nullopt;
  }
  const std::string terminated(uri);
  gchar* host = nullptr;
  const foundation::GCharPtr path(g_filename_from_uri(terminated.c_str(), &host, nullptr));
  const foundation::GCharPtr owned(host);
  if (!path || host || path.get()[0] != '/') {
    return std::nullopt;
  }
  return std::string(trimmed(path.get()));
}

std::string uriFromPath(const std::string& path) {
  const foundation::GCharPtr uri(g_filename_to_uri(path.c_str(), nullptr, nullptr));
  return uri ? std::string(uri.get()) : std::string();
}

std::string parentOf(std::string_view path) {
  path = trimmed(path);
  const std::size_t slash = path.rfind('/');
  if (slash == std::string_view::npos) {
    return ".";
  }
  return slash == 0 ? std::string("/") : std::string(path.substr(0, slash));
}

std::string nameOf(std::string_view path) {
  path = trimmed(path);
  const std::size_t slash = path.rfind('/');
  return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string join(std::string_view folder, std::string_view name) {
  std::string path(trimmed(folder));
  if (path.empty() || path.back() != '/') {
    path += '/';
  }
  path += name;
  return path;
}

bool isWithin(std::string_view path, std::string_view folder) {
  path = trimmed(path);
  folder = trimmed(folder);
  if (folder == "/") {
    return path.starts_with('/');
  }
  return path == folder ||
         (path.starts_with(folder) && path.size() > folder.size() && path[folder.size()] == '/');
}

std::optional<std::string> resolvedParent(const std::string& path) {
  const std::string name = nameOf(path);
  char resolved[PATH_MAX];
  if (!realpath(parentOf(path).c_str(), resolved)) {
    return std::nullopt;
  }
  return name.empty() ? std::string(resolved) : join(resolved, name);
}

std::string shownName(std::string_view name) {
  const std::string terminated(name);
  const foundation::GCharPtr shown(g_filename_display_name(terminated.c_str()));
  return displayText(shown.get(), kShownBytes);
}

bool isValidName(std::string_view name) {
  return !name.empty() && name != "." && name != ".." && name.size() <= NAME_MAX &&
         name.find('/') == std::string_view::npos && name.find('\0') == std::string_view::npos;
}

std::string availableName(const std::string& folder, const std::string& name, bool isFolder) {
  if (!exists(join(folder, name))) {
    return name;
  }
  // The extension stays at the end; a leading dot is part of the name.
  const std::size_t dot = isFolder ? std::string::npos : name.rfind('.');
  const bool extended = dot != std::string::npos && dot > 0;
  const std::string stem = extended ? name.substr(0, dot) : name;
  const std::string extension = extended ? name.substr(dot) : std::string();
  for (int copy = 2; copy < kMostCopies; ++copy) {
    const std::string suffix = " (" + std::to_string(copy) + ")";
    // Within the limit, shortening the stem at a character's start.
    std::size_t room = NAME_MAX - std::min<std::size_t>(NAME_MAX, suffix.size() + extension.size());
    std::string shortened = stem;
    if (shortened.size() > room) {
      while (room > 0 && (static_cast<unsigned char>(shortened[room]) & 0xC0) == 0x80) {
        --room;
      }
      shortened.resize(room);
    }
    const std::string candidate = shortened + suffix + extension;
    if (!exists(join(folder, candidate))) {
      return candidate;
    }
  }
  return name + "." + std::to_string(g_random_int());
}

}  // namespace veyrune::services
