// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Storage/Actions.h"

#include <algorithm>

namespace veyrune::services {
namespace {

template <typename Test>
bool all(const std::vector<FileEntry>& items, Test test) {
  return !items.empty() && std::all_of(items.begin(), items.end(), test);
}

}  // namespace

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
      return one && (location == Location::Recent || location == Location::Search);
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
    case FileAction::Paste:
      // Into the place itself, or into the one folder acted on.
      if (!context.clipboard) {
        return false;
      }
      if (items.empty()) {
        return browsable && context.writable;
      }
      return one && !trash && items.front().folder && items.front().canWrite;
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
