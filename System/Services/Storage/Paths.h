// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Local paths and file URIs as bytes: names need not be UTF-8. Only the paths
// that are asked about are read from the filesystem.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace veyrune::services {

// The local path of a file URI; nothing for other URIs or relative paths.
std::optional<std::string> pathFromUri(std::string_view uri);
// The URI of an absolute path.
std::string uriFromPath(const std::string& path);

// Without trailing slashes, except for the root itself.
std::string parentOf(std::string_view path);
std::string nameOf(std::string_view path);
std::string join(std::string_view folder, std::string_view name);
// Whether path is folder or lies below it.
bool isWithin(std::string_view path, std::string_view folder);

// The path with the symbolic links of its folders resolved, but not of the last
// part, which an operation acts on itself. Nothing if the folder is missing.
std::optional<std::string> resolvedParent(const std::string& path);

// A name as it is shown: valid UTF-8, safe and bounded.
std::string shownName(std::string_view name);

// Whether a name may be given to a file: not empty, "." or "..", without a
// slash or NUL byte, and within the filesystem's usual limit.
bool isValidName(std::string_view name);

// "name (2).ext" and so on, for the first of these that does not exist in folder.
std::string availableName(const std::string& folder, const std::string& name, bool isFolder);

}  // namespace veyrune::services
