// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// One file operation as the file-operation service and its consumers know it.
// Places are file URIs, so that names that are not UTF-8 are kept exactly.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace veyrune::services {

enum class OperationType : std::uint8_t {
  Copy,
  Move,
  Duplicate,
  Rename,
  CreateFolder,
  CreateFile,
  Trash,
  Restore,
  Delete,
  EmptyTrash,
};

enum class OperationState : std::uint8_t {
  Queued,
  Preparing,
  Running,
  Pausing,
  Paused,
  AwaitingDecision,
  Cancelling,
  CleaningUp,
  Completed,
  Cancelled,
  Failed,
};

enum class OperationAction : std::uint8_t { Pause, Resume, Cancel, Retry, Dismiss };

enum class ConflictChoice : std::uint8_t { Replace, KeepBoth, Skip };

// Something in the way at the destination, waiting for a decision.
struct Conflict {
  std::uint32_t serial = 0;  // names this question, so a late answer is refused
  std::string source;        // URI
  std::string destination;   // URI
  std::string name;          // for display
  bool sourceIsFolder = false;
  bool destinationIsFolder = false;
  std::uint64_t sourceBytes = 0;
  std::uint64_t destinationBytes = 0;
  std::int64_t sourceModified = 0;  // seconds since the epoch
  std::int64_t destinationModified = 0;
  // Whether Replace is safe: a folder replaces a folder by merging into it, a
  // folder and a file never replace each other, and nothing replaces what holds
  // it or what it holds.
  bool replaceable = false;
  // Whether the operation has other work, which skipping this item goes on with.
  bool others = false;
  // Whether more conflicts are foreseen, which a choice for all would answer.
  bool more = false;
  bool canReplace() const { return replaceable; }
  bool operator==(const Conflict&) const = default;
};

struct OperationRequest {
  OperationType type = OperationType::Copy;
  std::vector<std::string> sources;  // URIs
  std::string destination;           // the URI of a folder, for those that have one
  std::string name;                  // of what is created or renamed, in bytes
  bool fromClipboard = false;        // a paste of a cut, whose clipboard follows
};

struct OperationInfo {
  std::uint64_t id = 0;
  OperationType type = OperationType::Copy;
  OperationState state = OperationState::Queued;
  std::vector<std::string> sources;  // at most kListedSources of them
  std::uint32_t sourceCount = 0;
  std::string destination;
  std::string label;    // the first source's name, for display
  std::string current;  // what is being worked on, for display
  std::uint64_t bytesDone = 0;
  std::uint64_t bytesTotal = 0;  // 0 while not known
  std::uint32_t itemsDone = 0;
  std::uint32_t itemsTotal = 0;
  std::uint64_t speed = 0;          // bytes a second; 0 while not known
  std::int64_t secondsLeft = -1;    // -1 while not known
  std::string error;                // why it failed, or a warning
  std::vector<std::string> failed;  // the URIs that could not be done
  bool noTrash = false;             // what failed cannot be trashed at all
  bool fromClipboard = false;
  std::optional<Conflict> conflict;
  bool operator==(const OperationInfo&) const = default;
};

// How many sources an OperationInfo names.
inline constexpr std::size_t kListedSources = 64;

bool isFinished(OperationState state);
// Whether the work moves data and so shows in notifications.
bool isTransfer(OperationType type);
bool canPause(const OperationInfo& operation);
bool canResume(const OperationInfo& operation);
bool canCancel(const OperationInfo& operation);
bool canRetry(const OperationInfo& operation);
// The legal transitions of the lifecycle.
bool mayChange(OperationState from, OperationState to);

std::string_view toString(OperationType type);
std::string_view toString(OperationState state);
std::string_view toString(OperationAction action);
std::string_view toString(ConflictChoice choice);
std::optional<OperationType> operationType(std::string_view name);
std::optional<OperationState> operationState(std::string_view name);
std::optional<OperationAction> operationAction(std::string_view name);
std::optional<ConflictChoice> conflictChoice(std::string_view name);

}  // namespace veyrune::services
