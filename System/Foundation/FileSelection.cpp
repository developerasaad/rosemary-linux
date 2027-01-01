// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Foundation/FileSelection.h"

#include <glib.h>

#include "Foundation/Handle.h"

namespace veyrune::foundation {
namespace {

// Calls take for each line, without its end, until it refuses one.
template <typename Take>
bool forEachLine(std::string_view text, Take take) {
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\0')) {
      line.remove_suffix(1);
    }
    if (!line.empty() && !take(line)) {
      return false;
    }
  }
  return true;
}

bool add(FileSelection& selection, std::string_view uri) {
  if (selection.uris.size() >= kMaximumSelection || !isLocalFileUri(uri)) {
    return false;
  }
  selection.uris.emplace_back(uri);
  return true;
}

}  // namespace

bool isLocalFileUri(std::string_view uri) {
  // Raw bytes that are not UTF-8 could not travel over D-Bus.
  if (!uri.starts_with("file:///") || uri.find('\0') != std::string_view::npos ||
      !g_utf8_validate(uri.data(), static_cast<gssize>(uri.size()), nullptr)) {
    return false;
  }
  // Refuses escapes that would name a NUL byte or a slash.
  const std::string terminated(uri);
  gchar* host = nullptr;
  const GCharPtr path(g_filename_from_uri(terminated.c_str(), &host, nullptr));
  const GCharPtr owned(host);
  return path && !host && path.get()[0] == '/';
}

std::string copiedFilesText(const FileSelection& selection) {
  std::string text = selection.cut ? "cut" : "copy";
  for (const std::string& uri : selection.uris) {
    text += '\n';
    text += uri;
  }
  return text;
}

std::string uriListText(const FileSelection& selection) {
  std::string text;
  for (const std::string& uri : selection.uris) {
    text += uri;
    text += "\r\n";
  }
  return text;
}

std::optional<FileSelection> parseCopiedFiles(std::string_view text) {
  if (text.size() > kMaximumSelectionBytes) {
    return std::nullopt;
  }
  FileSelection selection;
  bool first = true;
  const bool whole = forEachLine(text, [&](std::string_view line) {
    if (first) {
      first = false;
      selection.cut = line == "cut";
      return selection.cut || line == "copy";
    }
    return add(selection, line);
  });
  if (!whole || selection.uris.empty()) {
    return std::nullopt;
  }
  return selection;
}

std::optional<FileSelection> parseUriList(std::string_view text, bool cut) {
  if (text.size() > kMaximumSelectionBytes) {
    return std::nullopt;
  }
  FileSelection selection{.cut = cut, .uris = {}};
  const bool whole = forEachLine(text, [&selection](std::string_view line) {
    // A comment of the format.
    return line.starts_with('#') || add(selection, line);
  });
  if (!whole || selection.uris.empty()) {
    return std::nullopt;
  }
  return selection;
}

}  // namespace veyrune::foundation
