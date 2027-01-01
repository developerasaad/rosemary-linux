// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What a user does with files, asked of the file-operation service with the
// shared dialogs: the same for the home screen, Files and any other consumer.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Foundation/FileSelection.h"
#include "Foundation/Gio.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Menu.h"
#include "Services/Applications/Applications.h"
#include "Services/Storage/Actions.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/FileOperations.h"

namespace veyrune::interface {

class FileCommands {
 public:
  struct Hooks {
    // Shows a short message over whatever is in front.
    std::function<void(const std::string&)> message;
    // Opens files with the application of a desktop entry.
    std::function<void(const std::string& entryId, const std::vector<std::string>& uris)> openWith;
    // An operation was started here, whose questions are asked here.
    std::function<void(std::uint64_t)> started;
    // A dialog was shown, such as to map the surface it is on.
    std::function<void()> asked;
  };
  FileCommands(services::FileOperations& operations, services::Applications& applications,
               toolkit::Dialogs& dialogs, Hooks hooks);
  FileCommands(const FileCommands&) = delete;
  FileCommands& operator=(const FileCommands&) = delete;

  // Opens a file with its default application; a folder with Files.
  void open(const services::FileEntry& entry);
  // Whether there is anything to open it with.
  bool canOpen(const services::FileEntry& entry) const;
  // The applications that can open the file, as items of a submenu; none where
  // there is no other choice than the one open() takes.
  std::vector<toolkit::MenuItem> openWithItems(const services::FileEntry& entry);
  // Pastes the clipboard's files into a folder: a copy, or the move of a cut.
  void paste(const foundation::FileSelection& selection, const std::string& folder);
  void copyTo(const std::vector<std::string>& uris, const std::string& folder);
  void moveTo(const std::vector<std::string>& uris, const std::string& folder);
  // Puts dropped files into a folder: a move where movable and they are on the
  // same storage, else a copy. Nothing happens to what is there already.
  void drop(const std::vector<std::string>& uris, const std::string& folder, bool movable);
  void duplicate(const std::vector<std::string>& uris);
  // Moves to Trash, and offers to delete for good what has no Trash.
  void trash(const std::vector<std::string>& uris);
  // Deletes for good, after asking. what names them, such as "photo.jpg".
  void remove(const std::vector<std::string>& uris, const std::string& what);
  void restore(const std::vector<std::string>& uris);
  void emptyTrash();
  // The names come from the editing of a name in place.
  void rename(const std::string& uri, const std::string& name);
  void create(const std::string& folder, bool isFolder, const std::string& name);

 private:
  // Reads the files again and calls then with those that the action still
  // applies to, as the filesystem may have changed since it was offered.
  void checked(services::FileAction action, const std::vector<std::string>& uris,
               std::function<void(std::vector<std::string>)> then);
  void start(services::OperationRequest request);
  // Starts a short operation and says why if it fails.
  void run(services::OperationRequest request, const std::string& failure);
  void moveToTrash(std::vector<std::string> uris);
  void ask(toolkit::DialogRequest request);
  void say(const std::string& message) const;
  // Records the use of a file, on a worker thread.
  void record(const services::FileEntry& entry, const std::string& application);

  services::FileOperations& operations_;
  services::Applications& applications_;
  toolkit::Dialogs& dialogs_;
  Hooks hooks_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

// "photo.jpg", or "3 items".
std::string describeSelection(const std::vector<services::FileEntry>& entries);

}  // namespace veyrune::interface
