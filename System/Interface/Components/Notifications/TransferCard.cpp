// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Notifications/TransferCard.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Progress.h"
#include "Interface/Components/SymbolButton.h"
#include "Interface/Components/Transfers/OperationRow.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {
namespace {

bool failedTransfer(const services::OperationInfo& operation) {
  return services::isTransfer(operation.type) &&
         operation.state == services::OperationState::Failed;
}

}  // namespace

TransferCard::TransferCard(Context& context)
    : toolkit::Panel(toolkit::ColorRole::SurfaceRaised, 20.0F, toolkit::Insets::all(4)),
      context_(context) {
  auto& column = emplace<toolkit::Linear>(toolkit::Axis::Vertical, 2.0F);
  auto& line = column.emplace<toolkit::Linear>(toolkit::Axis::Horizontal);
  header_ = &line.emplace<toolkit::ListRow>(std::string());
  header_->setFlex(1);
  header_->setOnClick([this] {
    // A result with nothing failed has nothing to unfold.
    const bool plain = results_ && std::none_of(context_.operations->list().begin(),
                                                context_.operations->list().end(), failedTransfer);
    if (plain && context_.showTransfers) {
      context_.notifications.dismiss(id_);
      context_.showTransfers();
      return;
    }
    setExpanded(!expanded_);
  });
  dismiss_ = &line.emplace<toolkit::SymbolButton>(context_.images, "action/close", "Dismiss");
  dismiss_->setAlign(toolkit::Align::Center, toolkit::Align::Center);
  dismiss_->setOnClick([this] { context_.notifications.dismiss(id_); });
  auto& inset = column.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 0.0F,
                                                toolkit::Insets::symmetric(12, 0));
  meter_ = &inset.emplace<toolkit::ProgressMeter>();
  details_ = &column.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 2.0F);
  group_ = &details_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 8.0F,
                                               toolkit::Insets::symmetric(12, 4));
  pauseAll_ = &group_->emplace<toolkit::Button>("Pause all", toolkit::ButtonStyle::Tonal);
  pauseAll_->setOnClick([this] { context_.operations->actAll(services::OperationAction::Pause); });
  resumeAll_ = &group_->emplace<toolkit::Button>("Resume all", toolkit::ButtonStyle::Tonal);
  resumeAll_->setOnClick(
      [this] { context_.operations->actAll(services::OperationAction::Resume); });
  cancelAll_ = &group_->emplace<toolkit::Button>("Cancel all", toolkit::ButtonStyle::Plain);
  cancelAll_->setOnClick(
      [this] { context_.operations->actAll(services::OperationAction::Cancel); });
  rows_ = &details_->emplace<toolkit::Linear>(toolkit::Axis::Vertical, 2.0F);
  details_->setVisible(false);
  subscription_ = context_.operations->changed().connect([this] { refresh(); });
}

void TransferCard::show(const services::Notification& notification) {
  id_ = notification.id;
  results_ = notification.kind == kTransferResultKind;
  header_->setTitle(notification.summary);
  header_->setSubtitle(notification.body);
  header_->setTrailing(toolkit::Trailing::Chevron);
  dismiss_->setVisible(!notification.ongoing);
  meter_->setVisible(notification.progress >= 0);
  meter_->setValue(static_cast<float>(notification.progress) / 100.0F);
  refresh();
  requestLayout();
}

void TransferCard::setExpanded(bool expanded) {
  expanded_ = expanded;
  details_->setVisible(expanded);
  refresh();
  requestLayout();
}

void TransferCard::refresh() {
  if (!expanded_) {
    return;
  }
  std::vector<const services::OperationInfo*> wanted;
  bool pausable = false;
  bool resumable = false;
  bool cancellable = false;
  for (const services::OperationInfo& operation : context_.operations->list()) {
    // Results list what failed; otherwise what is under way, and what failed.
    const bool failed = operation.state == services::OperationState::Failed;
    if (!services::isTransfer(operation.type) ||
        (services::isFinished(operation.state) && !failed) || (results_ && !failed)) {
      continue;
    }
    wanted.push_back(&operation);
    pausable = pausable || services::canPause(operation);
    resumable = resumable || services::canResume(operation);
    cancellable = cancellable || services::canCancel(operation);
  }
  pauseAll_->setVisible(pausable);
  resumeAll_->setVisible(resumable);
  cancelAll_->setVisible(cancellable);
  group_->setVisible(wanted.size() > 1 && (pausable || resumable || cancellable));
  bool same = wanted.size() == shown_.size();
  for (const services::OperationInfo* operation : wanted) {
    same = same && shown_.contains(operation->id);
  }
  if (!same) {
    rows_->clearChildren();
    shown_.clear();
    for (const services::OperationInfo* operation : wanted) {
      const std::uint64_t id = operation->id;
      auto& row = rows_->emplace<OperationRow>(OperationRow::Actions{
          .act = [this,
                  id](services::OperationAction action) { context_.operations->act(id, action); },
          .resolve =
              [this, id] {
                if (const auto resolve = context_.resolveOperation) {
                  resolve(id);
                }
              }});
      shown_[id] = &row;
    }
    requestLayout();
  }
  for (const services::OperationInfo* operation : wanted) {
    shown_[operation->id]->show(*operation);
  }
}

}  // namespace veyrune::interface
