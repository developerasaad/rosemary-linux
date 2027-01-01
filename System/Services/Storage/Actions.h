// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Which actions make sense for files, from where they are, what may be done to
// each and what the clipboard holds. Menus, buttons and keys ask the same rules,
// and a command asks them again before it acts.
#pragma once
#include <vector>

#include "Services/Storage/Entry.h"

namespace veyrune::services {

enum class FileAction {
  Open,
  OpenWith,
  Locate,  // shows the folder that holds it
  Select,
  SelectAll,
  Cut,
  Copy,
  Paste,
  Duplicate,
  Rename,
  CopyTo,
  MoveTo,
  Trash,
  Delete,  // for good
  Restore,
  EmptyTrash,
  NewFolder,
  NewFile,
  Properties,
};

enum class Location {
  Folder,
  Trash,
  Recent,
  Search,  // results from anywhere below a folder
  Home,    // the files of the home screen's folder
};

// What an action would act on.
struct ActionContext {
  Location location = Location::Folder;
  std::vector<FileEntry> items = {};  // the items acted on; none for the place itself
  bool writable = false;              // the place takes new files
  bool clipboard = false;             // there are files on the clipboard
  bool picking = false;               // a destination is being chosen
  bool trashEmpty = true;             // of the Trash, for emptying it
  bool listed = false;                // the place shows items
};

bool applies(FileAction action, const ActionContext& context);

}  // namespace veyrune::services
