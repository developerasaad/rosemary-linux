// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Transfers/ConflictWatch.h"

#include <glib.h>

#include <string>
#include <vector>

#include "Foundation/Handle.h"
#include "Services/Storage/Entry.h"

namespace veyrune::interface {
namespace {

std::string moment(std::int64_t seconds) {
  const foundation::Handle<GDateTime, g_date_time_unref> when(
      g_date_time_new_from_unix_local(seconds));
  if (!when) {
    return {};
  }
  const foundation::GCharPtr text(g_date_time_format(when.get(), "%-e %b %Y, %H:%M"));
  return text ? std::string(text.get()) : std::string();
}

std::string described(bool folder, std::uint64_t bytes, std::int64_t modified) {
  std::string text = folder ? std::string("Folder") : services::formattedSize(bytes);
  if (const std::string when = moment(modified); !when.empty()) {
    text += ", " + when;
  }
  return text;
}

struct Choice {
  std::string label;
  services::ConflictChoice choice;
  bool all;
  bool cancel;
};

std::vector<Choice> choicesFor(const services::Conflict& conflict) {
  using services::ConflictChoice;
  std::vector<Choice> choices;
  if (conflict.canReplace()) {
    choices.push_back({conflict.sourceIsFolder ? "Merge folders" : "Replace",
                       ConflictChoice::Replace, false, false});
  }
  choices.push_back({"Keep both", ConflictChoice::KeepBoth, false, false});
  choices.push_back({"Skip", ConflictChoice::Skip, false, false});
  if (conflict.canReplace()) {
    choices.push_back({"Replace all", ConflictChoice::Replace, true, false});
  }
  choices.push_back({"Keep both for all", ConflictChoice::KeepBoth, true, false});
  choices.push_back({"Skip all", ConflictChoice::Skip, true, false});
  choices.push_back({"Cancel the operation", ConflictChoice::Skip, false, true});
  return choices;
}

}  // namespace

ConflictWatch::ConflictWatch(services::FileOperations& operations, toolkit::Dialogs& dialogs,
                             std::function<bool(const services::OperationInfo&)> wanted)
    : operations_(operations), dialogs_(dialogs), wanted_(std::move(wanted)) {
  subscription_ = operations_.changed().connect([this] { refresh(); });
  refresh();
}

void ConflictWatch::refresh() {
  if (shownOperation_ != 0) {
    const services::OperationInfo* shown = operations_.find(shownOperation_);
    if (!shown || !shown->conflict || shown->conflict->serial != shownSerial_) {
      // Answered elsewhere, or no longer asked.
      dialogs_.close(dialog_);
      shownOperation_ = 0;
    } else {
      return;
    }
  }
  for (const services::OperationInfo& operation : operations_.list()) {
    if (operation.conflict && operation.state == services::OperationState::AwaitingDecision &&
        !asked_.contains({operation.id, operation.conflict->serial}) && wanted_ &&
        wanted_(operation)) {
      show(operation);
      return;
    }
  }
}

void ConflictWatch::ask(std::uint64_t operation) {
  const services::OperationInfo* found = operations_.find(operation);
  if (found && found->conflict) {
    show(*found);
  }
}

void ConflictWatch::show(const services::OperationInfo& operation) {
  const services::Conflict conflict = *operation.conflict;
  asked_.insert({operation.id, conflict.serial});
  const std::vector<Choice> choices = choicesFor(conflict);
  std::vector<std::string> labels;
  for (const Choice& choice : choices) {
    labels.push_back(choice.label);
  }
  const std::uint64_t id = operation.id;
  shownOperation_ = id;
  shownSerial_ = conflict.serial;
  dialog_ = dialogs_.show(
      {.title = "\u201C" + conflict.name + "\u201D already exists",
       .message = "There: " +
                  described(conflict.destinationIsFolder, conflict.destinationBytes,
                            conflict.destinationModified) +
                  "\nNew: " +
                  described(conflict.sourceIsFolder, conflict.sourceBytes, conflict.sourceModified),
       .choices = labels,
       .accept = {},
       .reject = "Later",
       .accepted =
           [this, id, serial = conflict.serial, choices](const std::vector<std::string>& values) {
             shownOperation_ = 0;
             if (values.empty()) {
               return;
             }
             const std::size_t index = std::stoul(values.front());
             if (index >= choices.size()) {
               return;
             }
             if (choices[index].cancel) {
               operations_.act(id, services::OperationAction::Cancel);
             } else {
               operations_.resolve(id, serial, choices[index].choice, choices[index].all);
             }
           },
       .rejected = [this] { shownOperation_ = 0; },
       .owner = std::weak_ptr<const void>(alive_),
       .key = "conflict " + std::to_string(id) + " " + std::to_string(conflict.serial),
       .dismissible = true,
       .fill = true});
  if (const auto asking = asking_) {
    asking();
  }
}

}  // namespace veyrune::interface
