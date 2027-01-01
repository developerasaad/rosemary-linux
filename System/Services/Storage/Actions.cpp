// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Storage/Actions.h"

#include <algorithm>
#include <string_view>

namespace veyrune::services {
namespace {

template <typename Test>
bool all(const std::vector<FileEntry>& items, Test test) {
  return !items.empty() && std::all_of(items.begin(), items.end(), test);
}

// Without a trailing slash, but for the root.
std::string_view trimmed(std::string_view uri) {
  while (uri.size() > std::string_view("file:///").size() && uri.back() == '/') {
    uri.remove_suffix(1);
  }
  return uri;
}

std::string_view parent(std::string_view uri) {
  uri = trimmed(uri);
  const std::size_t slash = uri.rfind('/');
  if (slash == std::string_view::npos) {
    return {};
  }
  // The parent of what is in the root is the root, slash and all.
  return slash < std::string_view("file:///").size() ? uri.substr(0, slash + 1)
                                                     : uri.substr(0, slash);
}

bool within(std::string_view uri, std::string_view folder) {
  uri = trimmed(uri);
  folder = trimmed(folder);
  if (uri == folder) {
    return true;
  }
  if (!uri.starts_with(folder)) {
    return false;
  }
  return folder.ends_with('/') || (uri.size() > folder.size() && uri[folder.size()] == '/');
}

}  // namespace

bool canPutInto(const std::vector<std::string>& sources, const std::string& folder) {
  return !sources.empty() && !folder.empty() &&
         std::none_of(sources.begin(), sources.end(),
                      [&folder](const std::string& source) { return within(folder, source); });
}

bool alreadyIn(const std::vector<std::string>& sources, const std::string& folder) {
  return !sources.empty() &&
         std::all_of(sources.begin(), sources.end(), [&folder](const std::string& source) {
           return parent(source) == trimmed(folder);
         });
}

bool applies(FileAction action, const ActionContext& context) {
  const std::vector<FileEntry>& items = context.items;
  const Location location = context.location;
  const bool trash = location == Location::Trash;
  const bool browsable = location == Location::Folder || location == Location::Home;
  const bool one = items.size() == 1;
  const bool readable = all(items, [](const FileEntry& each) { return each.canRead; });
  const bool removable = all(items, [](const FileEntry& each) { return each.canDelete; });
  // While a destination is chosen, only a folder for it can be made.
  if (context.picking) {
    return action == FileAction::NewFolder && items.empty() && context.writable && browsable;
  }
  switch (action) {
    case FileAction::Open:
      return one && !trash && readable;
    case FileAction::OpenWith:
      return one && !trash && readable && !items.front().folder;
    case FileAction::Locate:
      // Elsewhere an item is already where it is shown; a link points elsewhere.
      return one && (location == Location::Recent || location == Location::Search ||
                     (browsable && items.front().link && !items.front().broken));
    case FileAction::Select:
      return items.empty() ? context.listed : one;
    case FileAction::SelectAll:
      return context.listed;
    case FileAction::Cut:
    case FileAction::MoveTo:
      return !trash && removable;
    case FileAction::Copy:
    case FileAction::CopyTo:
      return !trash && readable;
    case FileAction::Paste: {
      // Into the place itself, or into the one folder acted on.
      if (!context.clipboard) {
        return false;
      }
      const bool taken = items.empty()
                             ? browsable && context.writable
                             : one && !trash && items.front().folder && items.front().canWrite;
      if (!taken || context.clipboardUris.empty()) {
        return taken;
      }
      // Never into itself, and moving to where it already is does nothing.
      const std::string& target = items.empty() ? context.folder : items.front().uri;
      return target.empty() ||
             (canPutInto(context.clipboardUris, target) &&
              !(context.clipboardCut && alreadyIn(context.clipboardUris, target)));
    }
    case FileAction::Duplicate:
      return browsable && context.writable && readable;
    case FileAction::Rename:
      return one && !trash && items.front().canRename;
    case FileAction::Trash:
      return !trash && all(items, [](const FileEntry& each) { return each.canTrash; });
    case FileAction::Delete:
      return removable;
    case FileAction::Restore:
      return trash && !items.empty();
    case FileAction::EmptyTrash:
      return trash && items.empty() && !context.trashEmpty;
    case FileAction::NewFolder:
    case FileAction::NewFile:
      return items.empty() && browsable && context.writable;
    case FileAction::Properties:
      return one || (items.empty() && location == Location::Folder);
  }
  return false;
}

}  // namespace veyrune::services
