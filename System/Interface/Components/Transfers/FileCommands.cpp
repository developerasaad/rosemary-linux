// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Transfers/FileCommands.h"

#include <utility>

#include "Services/Storage/Paths.h"
#include "Services/Storage/Places.h"

namespace veyrune::interface {
namespace {

constexpr const char* kFiles = "org.veyrune.Files.desktop";

}  // namespace

std::string describeSelection(const std::vector<services::FileEntry>& entries) {
  if (entries.size() == 1) {
    return "\u201C" + entries.front().name + "\u201D";
  }
  return std::to_string(entries.size()) + " items";
}

FileCommands::FileCommands(services::FileOperations& operations,
                           services::Applications& applications, toolkit::Dialogs& dialogs,
                           Hooks hooks)
    : operations_(operations),
      applications_(applications),
      dialogs_(dialogs),
      hooks_(std::move(hooks)) {}

void FileCommands::say(const std::string& message) const {
  if (hooks_.message) {
    hooks_.message(message);
  }
}

void FileCommands::ask(toolkit::DialogRequest request) {
  request.owner = std::weak_ptr<const void>(alive_);
  dialogs_.show(std::move(request));
  if (hooks_.asked) {
    hooks_.asked();
  }
}

void FileCommands::open(const services::FileEntry& entry) {
  if (entry.folder) {
    hooks_.openWith(kFiles, {entry.uri});
    return;
  }
  const std::optional<services::FileHandler> handler = applications_.defaultFor(entry.mime);
  if (!handler) {
    openWith(entry);
    return;
  }
  record(entry, handler->name);
  hooks_.openWith(handler->id, {entry.uri});
}

void FileCommands::record(const services::FileEntry& entry, const std::string& application) {
  services::runInThread<bool>(
      cancellable_.get(),
      [uri = entry.uri, mime = entry.mime, application] {
        services::recordRecent(uri, mime, application);
        return true;
      },
      [](bool&) {});
}

void FileCommands::openWith(const services::FileEntry& entry) {
  const std::vector<services::FileHandler> handlers = applications_.handlersFor(entry.mime);
  if (handlers.empty()) {
    say("No application can open \u201C" + entry.name + "\u201D");
    return;
  }
  std::vector<std::string> names;
  for (const services::FileHandler& handler : handlers) {
    names.push_back(handler.name);
  }
  ask({.title = "Open with",
       .choices = names,
       .accept = {},
       .accepted =
           [this, handlers, entry](const std::vector<std::string>& values) {
             const std::size_t index = std::stoul(values.at(0));
             if (index < handlers.size()) {
               record(entry, handlers[index].name);
               hooks_.openWith(handlers[index].id, {entry.uri});
             }
           },
       .dismissible = true});
}

std::vector<toolkit::MenuItem> FileCommands::openWithItems(const services::FileEntry& entry) {
  std::vector<toolkit::MenuItem> items;
  for (const services::FileHandler& handler : applications_.handlersFor(entry.mime)) {
    items.push_back({.label = handler.name, .activate = [this, handler, entry] {
                       record(entry, handler.name);
                       hooks_.openWith(handler.id, {entry.uri});
                     }});
  }
  return items;
}

void FileCommands::checked(services::FileAction action, const std::vector<std::string>& uris,
                           std::function<void(std::vector<std::string>)> then) {
  services::runInThread<std::vector<services::FileEntry>>(
      cancellable_.get(),
      [uris] {
        std::vector<services::FileEntry> found;
        for (const std::string& uri : uris) {
          if (std::optional<services::FileEntry> entry = services::queryEntry(uri)) {
            found.push_back(std::move(*entry));
          }
        }
        return found;
      },
      [this, action, asked = uris.size(),
       then = std::move(then)](std::vector<services::FileEntry>& found) {
        if (found.size() < asked) {
          say(found.empty() ? "It is no longer there" : "Some items are no longer there");
        }
        if (found.empty()) {
          return;
        }
        std::vector<std::string> present;
        for (const services::FileEntry& entry : found) {
          present.push_back(entry.uri);
        }
        const bool trash = action == services::FileAction::Restore;
        if (!services::applies(
                action, {.location = trash ? services::Location::Trash : services::Location::Folder,
                         .items = std::move(found),
                         .writable = true})) {
          say("That can no longer be done");
          return;
        }
        then(std::move(present));
      });
}

void FileCommands::start(services::OperationRequest request) {
  operations_.start(std::move(request), [this, alive = std::weak_ptr<const bool>(alive_)](
                                            const foundation::Result<std::uint64_t>& id) {
    if (alive.expired()) {
      return;
    }
    if (!id) {
      say(id.error().message);
    } else if (hooks_.started) {
      hooks_.started(id.value());
    }
  });
}

void FileCommands::run(services::OperationRequest request, const std::string& failure) {
  const std::weak_ptr<const bool> alive = alive_;
  operations_.run(
      std::move(request),
      [this, alive, failure](const foundation::Result<void>& refused) {
        if (!alive.expired() && !refused) {
          say(failure + ": " + refused.error().message);
        }
      },
      [this, alive, failure](const services::OperationInfo& outcome) {
        if (!alive.expired() && outcome.state == services::OperationState::Failed) {
          say(failure + ": " + outcome.error);
        }
      });
}

void FileCommands::paste(const foundation::FileSelection& selection, const std::string& folder) {
  start({.type = selection.cut ? services::OperationType::Move : services::OperationType::Copy,
         .sources = selection.uris,
         .destination = folder,
         .name = {},
         .fromClipboard = selection.cut});
}

void FileCommands::copyTo(const std::vector<std::string>& uris, const std::string& folder) {
  checked(services::FileAction::CopyTo, uris, [this, folder](std::vector<std::string> present) {
    start({.type = services::OperationType::Copy,
           .sources = std::move(present),
           .destination = folder,
           .name = {},
           .fromClipboard = false});
  });
}

void FileCommands::moveTo(const std::vector<std::string>& uris, const std::string& folder) {
  checked(services::FileAction::MoveTo, uris, [this, folder](std::vector<std::string> present) {
    start({.type = services::OperationType::Move,
           .sources = std::move(present),
           .destination = folder,
           .name = {},
           .fromClipboard = false});
  });
}

void FileCommands::duplicate(const std::vector<std::string>& uris) {
  checked(services::FileAction::Duplicate, uris, [this](std::vector<std::string> present) {
    start({.type = services::OperationType::Duplicate,
           .sources = std::move(present),
           .destination = {},
           .name = {},
           .fromClipboard = false});
  });
}

void FileCommands::trash(const std::vector<std::string>& uris) {
  checked(services::FileAction::Trash, uris,
          [this](std::vector<std::string> present) { moveToTrash(std::move(present)); });
}

void FileCommands::moveToTrash(std::vector<std::string> uris) {
  const std::weak_ptr<const bool> alive = alive_;
  operations_.run(
      {.type = services::OperationType::Trash,
       .sources = uris,
       .destination = {},
       .name = {},
       .fromClipboard = false},
      [this, alive](const foundation::Result<void>& refused) {
        if (!alive.expired() && !refused) {
          say("Could not move to Trash: " + refused.error().message);
        }
      },
      [this, alive](const services::OperationInfo& outcome) {
        if (alive.expired() || outcome.state != services::OperationState::Failed) {
          return;
        }
        if (!outcome.noTrash) {
          say("Could not move to Trash: " + outcome.error);
          return;
        }
        // Said plainly, and only with the user's word.
        const std::vector<std::string> failed = outcome.failed;
        ask({.title = "Delete permanently?",
             .message = failed.size() == 1
                            ? "This storage has no Trash. Deleting the item can't be undone."
                            : "This storage has no Trash. Deleting these items can't be undone.",
             .accept = "Delete",
             .accepted = [this, failed](const std::vector<std::string>&) {
               run({.type = services::OperationType::Delete,
                    .sources = failed,
                    .destination = {},
                    .name = {},
                    .fromClipboard = false},
                   "Could not delete");
             }});
      });
}

void FileCommands::remove(const std::vector<std::string>& uris, const std::string& what) {
  ask({.title = "Delete " + what + " permanently?",
       .message = "This can't be undone.",
       .accept = "Delete",
       .accepted = [this, uris](const std::vector<std::string>&) {
         checked(services::FileAction::Delete, uris, [this](std::vector<std::string> present) {
           start({.type = services::OperationType::Delete,
                  .sources = std::move(present),
                  .destination = {},
                  .name = {},
                  .fromClipboard = false});
         });
       }});
}

void FileCommands::restore(const std::vector<std::string>& uris) {
  checked(services::FileAction::Restore, uris, [this](std::vector<std::string> present) {
    start({.type = services::OperationType::Restore,
           .sources = std::move(present),
           .destination = {},
           .name = {},
           .fromClipboard = false});
  });
}

void FileCommands::emptyTrash() {
  ask({.title = "Empty Trash?",
       .message = "Everything in Trash is deleted permanently.",
       .accept = "Empty",
       .accepted = [this](const std::vector<std::string>&) {
         start({.type = services::OperationType::EmptyTrash,
                .sources = {},
                .destination = {},
                .name = {},
                .fromClipboard = false});
       }});
}

void FileCommands::rename(const services::FileEntry& entry) {
  const std::optional<std::string> path = services::pathFromUri(entry.uri);
  if (!path) {
    return;
  }
  const std::string current = services::nameOf(*path);
  ask({.title = "Rename",
       .fields = {{.placeholder = "Name", .initial = entry.name}},
       .accept = "Rename",
       .accepted = [this, uri = entry.uri, current](const std::vector<std::string>& values) {
         const std::string name = values.empty() ? std::string() : values.front();
         if (name == current || name.empty()) {
           return;
         }
         if (!services::isValidName(name)) {
           say("That name isn't allowed");
           return;
         }
         checked(services::FileAction::Rename, {uri},
                 [this, name](std::vector<std::string> present) {
                   run({.type = services::OperationType::Rename,
                        .sources = std::move(present),
                        .destination = {},
                        .name = name,
                        .fromClipboard = false},
                       "Could not rename");
                 });
       }});
}

void FileCommands::create(const std::string& folder, bool isFolder) {
  ask({.title = isFolder ? "New folder" : "New file",
       .fields = {{.placeholder = "Name", .initial = isFolder ? "New folder" : "New file.txt"}},
       .accept = "Create",
       .accepted = [this, folder, isFolder](const std::vector<std::string>& values) {
         const std::string name = values.empty() ? std::string() : values.front();
         if (!services::isValidName(name)) {
           say("That name isn't allowed");
           return;
         }
         run({.type = isFolder ? services::OperationType::CreateFolder
                               : services::OperationType::CreateFile,
              .sources = {},
              .destination = folder,
              .name = name,
              .fromClipboard = false},
             "Could not create it");
       }});
}

}  // namespace veyrune::interface
