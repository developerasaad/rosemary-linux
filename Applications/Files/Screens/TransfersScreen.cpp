// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Screens/TransfersScreen.h"

#include <vector>

#include "Applications/Files/Files.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Transfers/OperationRow.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::files {

TransfersScreen::TransfersScreen(FilesApp& app) : app_(app) {
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  column_->emplace<toolkit::ScreenHeader>(app_.environment().images, "Transfers",
                                          [this] { app_.pop(); });
  auto& scroll = column_->emplace<toolkit::ScrollView>();
  scroll.setFlex(1);
  auto& content = scroll.setContent(std::make_unique<toolkit::Linear>(
      toolkit::Axis::Vertical, 8.0F, toolkit::Insets{16, 4, 16, 32}));
  empty_ = &content.emplace<toolkit::Label>("No transfers", toolkit::TextRole::Label,
                                            toolkit::ColorRole::TextSecondary);
  empty_->setAlignment(toolkit::TextAlignment::Center);
  rows_ = &content.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  subscription_ = app_.environment().operations.changed().connect([this] { refresh(); });
  refresh();
}

void TransfersScreen::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
}

void TransfersScreen::refresh() {
  std::vector<const services::OperationInfo*> wanted;
  for (const services::OperationInfo& operation : app_.environment().operations.list()) {
    // Newest first; quick operations only when they failed.
    if (services::isTransfer(operation.type) ||
        operation.state == services::OperationState::Failed) {
      wanted.insert(wanted.begin(), &operation);
    }
  }
  bool same = wanted.size() == shown_.size();
  for (const services::OperationInfo* operation : wanted) {
    same = same && shown_.contains(operation->id);
  }
  if (!same) {
    rows_->clearChildren();
    shown_.clear();
    for (const services::OperationInfo* operation : wanted) {
      const std::uint64_t id = operation->id;
      auto& card = rows_->emplace<toolkit::Panel>(toolkit::ColorRole::Surface, 20.0F);
      auto& row = card.emplace<interface::OperationRow>(
          interface::OperationRow::Actions{.act =
                                               [this, id](services::OperationAction action) {
                                                 app_.environment().operations.act(id, action);
                                               },
                                           .resolve = [this, id] { app_.ask(id); }});
      shown_[id] = &row;
    }
    requestLayout();
  }
  for (const services::OperationInfo* operation : wanted) {
    shown_[operation->id]->show(*operation);
  }
  empty_->setVisible(wanted.empty());
}

}  // namespace veyrune::files
