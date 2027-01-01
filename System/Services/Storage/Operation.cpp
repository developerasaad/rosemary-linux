// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Operation.h"

#include <array>
#include <cstddef>

namespace veyrune::services {
namespace {

constexpr std::array<std::string_view, 10> kTypes = {
    "copy",        "move",  "duplicate", "rename", "create-folder",
    "create-file", "trash", "restore",   "delete", "empty-trash"};
constexpr std::array<std::string_view, 11> kStates = {
    "queued",     "preparing",   "running",   "pausing",   "paused", "awaiting-decision",
    "cancelling", "cleaning-up", "completed", "cancelled", "failed"};
constexpr std::array<std::string_view, 5> kActions = {"pause", "resume", "cancel", "retry",
                                                      "dismiss"};
constexpr std::array<std::string_view, 3> kChoices = {"replace", "keep-both", "skip"};

template <typename Enum, std::size_t N>
std::string_view named(const std::array<std::string_view, N>& names, Enum value) {
  return names.at(static_cast<std::size_t>(value));
}

template <typename Enum, std::size_t N>
std::optional<Enum> parsed(const std::array<std::string_view, N>& names, std::string_view name) {
  for (std::size_t i = 0; i < N; ++i) {
    if (names[i] == name) {
      return static_cast<Enum>(i);
    }
  }
  return std::nullopt;
}

}  // namespace

bool isFinished(OperationState state) {
  return state == OperationState::Completed || state == OperationState::Cancelled ||
         state == OperationState::Failed;
}

bool isTransfer(OperationType type) {
  return type == OperationType::Copy || type == OperationType::Move ||
         type == OperationType::Duplicate || type == OperationType::Restore ||
         type == OperationType::Delete || type == OperationType::EmptyTrash;
}

bool canPause(const OperationInfo& operation) {
  return isTransfer(operation.type) && (operation.state == OperationState::Queued ||
                                        operation.state == OperationState::Preparing ||
                                        operation.state == OperationState::Running);
}

bool canResume(const OperationInfo& operation) { return operation.state == OperationState::Paused; }

bool canCancel(const OperationInfo& operation) {
  return !isFinished(operation.state) && operation.state != OperationState::Cancelling &&
         operation.state != OperationState::CleaningUp;
}

bool canRetry(const OperationInfo& operation) {
  return operation.state == OperationState::Failed && isTransfer(operation.type);
}

bool mayChange(OperationState from, OperationState to) {
  using State = OperationState;
  switch (from) {
    case State::Queued:
      return to == State::Preparing || to == State::Running || to == State::Paused ||
             to == State::Cancelling || to == State::Cancelled || to == State::CleaningUp;
    case State::Preparing:
    case State::Running:
      return to == State::Preparing || to == State::Running || to == State::Pausing ||
             to == State::Paused || to == State::AwaitingDecision || to == State::Cancelling ||
             to == State::Completed || to == State::Cancelled || to == State::Failed;
    case State::Pausing:
      // The work may finish before it reaches a point to stop at.
      return to == State::Paused || to == State::AwaitingDecision || to == State::Cancelling ||
             to == State::Completed || to == State::Cancelled || to == State::Failed;
    case State::Paused:
    case State::AwaitingDecision:
      return to == State::Queued || to == State::Cancelling || to == State::Cancelled;
    case State::Cancelling:
      return to == State::CleaningUp || to == State::Cancelled || to == State::Completed ||
             to == State::Failed;
    case State::CleaningUp:
      return to == State::Cancelled || to == State::Failed;
    case State::Failed:
      return to == State::Queued;  // retried
    case State::Completed:
    case State::Cancelled:
      return false;
  }
  return false;
}

std::string_view toString(OperationType type) { return named(kTypes, type); }
std::string_view toString(OperationState state) { return named(kStates, state); }
std::string_view toString(OperationAction action) { return named(kActions, action); }
std::string_view toString(ConflictChoice choice) { return named(kChoices, choice); }

std::optional<OperationType> operationType(std::string_view name) {
  return parsed<OperationType>(kTypes, name);
}
std::optional<OperationState> operationState(std::string_view name) {
  return parsed<OperationState>(kStates, name);
}
std::optional<OperationAction> operationAction(std::string_view name) {
  return parsed<OperationAction>(kActions, name);
}
std::optional<ConflictChoice> conflictChoice(std::string_view name) {
  return parsed<ConflictChoice>(kChoices, name);
}

}  // namespace veyrune::services
