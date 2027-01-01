// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Files on the clipboard, in the formats that Linux applications share: a
// text/uri-list, x-special/gnome-copied-files, whose first line says whether
// they were cut, and KDE's mark of a cut. Only local files are taken.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace veyrune::foundation {

inline constexpr const char* kCopiedFilesType = "x-special/gnome-copied-files";
inline constexpr const char* kUriListType = "text/uri-list";
inline constexpr const char* kCutType = "application/x-kde-cutselection";

// What one clipboard may name, and how large its text may be.
inline constexpr std::size_t kMaximumSelection = 10000;
inline constexpr std::size_t kMaximumSelectionBytes = std::size_t{4} << 20;

struct FileSelection {
  bool cut = false;
  std::vector<std::string> uris;
  bool operator==(const FileSelection&) const = default;
};

// A file URI of an absolute local path, without a host or a NUL byte.
bool isLocalFileUri(std::string_view uri);

std::string copiedFilesText(const FileSelection& selection);
std::string uriListText(const FileSelection& selection);

// Nothing for text that names no local files, or anything that is not one.
std::optional<FileSelection> parseCopiedFiles(std::string_view text);
std::optional<FileSelection> parseUriList(std::string_view text, bool cut);

}  // namespace veyrune::foundation
