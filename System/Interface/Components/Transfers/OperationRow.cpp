// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Transfers/OperationRow.h"

#include <cstdint>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Progress.h"
#include "Services/Storage/Entry.h"

namespace veyrune::interface {
namespace {

const char* verb(services::OperationType type, bool finished) {
  using Type = services::OperationType;
  switch (type) {
    case Type::Copy:
    case Type::Duplicate:
      return finished ? "Copy" : "Copying";
    case Type::Move:
      return finished ? "Move" : "Moving";
    case Type::Rename:
      return finished ? "Rename" : "Renaming";
    case Type::CreateFolder:
    case Type::CreateFile:
      return finished ? "Create" : "Creating";
    case Type::Trash:
      return finished ? "Move to Trash" : "Moving to Trash";
    case Type::Restore:
      return finished ? "Restore" : "Restoring";
    case Type::Delete:
    case Type::EmptyTrash:
      return finished ? "Delete" : "Deleting";
  }
  return "";
}

std::string timeLeft(std::int64_t seconds) {
  if (seconds < 60) {
    return std::to_string(seconds) + " s left";
  }
  if (seconds < 3600) {
    return std::to_string((seconds + 30) / 60) + " min left";
  }
  return std::to_string((seconds + 1800) / 3600) + " h left";
}

}  // namespace

std::string operationTitle(const services::OperationInfo& operation) {
  const std::string what = operation.sourceCount > 1
                               ? std::to_string(operation.sourceCount) + " items"
                               : operation.label;
  if (operation.type == services::OperationType::EmptyTrash) {
    return "Emptying Trash";
  }
  return std::string(verb(operation.type, services::isFinished(operation.state))) + " " + what;
}

std::string operationDetail(const services::OperationInfo& operation) {
  using State = services::OperationState;
  std::string progress;
  if (operation.bytesTotal > 0) {
    progress = services::formattedSize(operation.bytesDone) + " of " +
               services::formattedSize(operation.bytesTotal);
  } else if (operation.itemsTotal > 1) {
    progress = std::to_string(operation.itemsDone) + " of " + std::to_string(operation.itemsTotal) +
               " items";
  }
  const auto with = [&progress](const std::string& state) {
    return progress.empty() ? state : state + " \u00B7 " + progress;
  };
  switch (operation.state) {
    case State::Queued:
      return "Waiting";
    case State::Preparing:
      return "Preparing\u2026";
    case State::Running: {
      if (progress.empty()) {
        return operation.current.empty() ? std::string("Working\u2026") : operation.current;
      }
      if (operation.secondsLeft >= 0) {
        return progress + " \u00B7 " + timeLeft(operation.secondsLeft);
      }
      return progress;
    }
    case State::Pausing:
      return with("Pausing\u2026");
    case State::Paused:
      return with(operation.error.empty() ? std::string("Paused") : operation.error);
    case State::AwaitingDecision:
      return "Needs your decision";
    case State::Cancelling:
    case State::CleaningUp:
      return "Cancelling\u2026";
    case State::Completed:
      return "Done";
    case State::Cancelled:
      return operation.error.empty() ? std::string("Cancelled") : operation.error;
    case State::Failed:
      return operation.error.empty() ? std::string("Failed") : operation.error;
  }
  return {};
}

OperationRow::OperationRow(Actions actions)
    : toolkit::Linear(toolkit::Axis::Vertical, 6.0F, toolkit::Insets::symmetric(12, 10)),
      actions_(std::move(actions)) {
  title_ = &emplace<toolkit::Label>("", toolkit::TextRole::Body);
  detail_ =
      &emplace<toolkit::Label>("", toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary);
  detail_->setMaxLines(2);
  meter_ = &emplace<toolkit::ProgressMeter>();
  controls_ = &emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 8.0F);
}

void OperationRow::show(const services::OperationInfo& operation) {
  title_->setText(operationTitle(operation));
  detail_->setText(operationDetail(operation));
  detail_->setColor(operation.state == services::OperationState::Failed
                        ? toolkit::ColorRole::Error
                        : toolkit::ColorRole::TextSecondary);
  const bool measured = operation.bytesTotal > 0 || operation.itemsTotal > 1;
  const bool finished = services::isFinished(operation.state);
  meter_->setVisible(measured && !finished);
  if (operation.bytesTotal > 0) {
    meter_->setValue(static_cast<float>(static_cast<double>(operation.bytesDone) /
                                        static_cast<double>(operation.bytesTotal)));
  } else if (operation.itemsTotal > 0) {
    meter_->setValue(static_cast<float>(operation.itemsDone) /
                     static_cast<float>(operation.itemsTotal));
  }
  rebuildControls(operation);
}

void OperationRow::rebuildControls(const services::OperationInfo& operation) {
  using Action = services::OperationAction;
  std::vector<std::pair<std::string, Action>> wanted;
  const bool asking = operation.state == services::OperationState::AwaitingDecision;
  if (services::canPause(operation)) {
    wanted.emplace_back("Pause", Action::Pause);
  }
  if (services::canResume(operation)) {
    wanted.emplace_back("Resume", Action::Resume);
  }
  if (services::canRetry(operation)) {
    wanted.emplace_back("Retry", Action::Retry);
  }
  if (services::canCancel(operation)) {
    wanted.emplace_back("Cancel", Action::Cancel);
  }
  if (services::isFinished(operation.state)) {
    wanted.emplace_back("Dismiss", Action::Dismiss);
  }
  std::string key = asking ? "choose " : "";
  for (const auto& [label, action] : wanted) {
    key += label + ' ';
  }
  if (key == shownControls_) {
    return;
  }
  shownControls_ = std::move(key);
  controls_->clearChildren();
  if (asking) {
    auto& choose = controls_->emplace<toolkit::Button>("Choose", toolkit::ButtonStyle::Tonal);
    choose.setOnClick([this] {
      if (const auto resolve = actions_.resolve) {
        resolve();
      }
    });
  }
  for (const auto& [label, action] : wanted) {
    auto& button = controls_->emplace<toolkit::Button>(label, toolkit::ButtonStyle::Plain);
    button.setOnClick([this, action] {
      if (const auto act = actions_.act) {
        act(action);
      }
    });
  }
  controls_->setVisible(!controls_->children().empty());
  requestLayout();
}

}  // namespace veyrune::interface
