// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Transfers/FileActions.h"

#include <utility>

namespace veyrune::interface {

toolkit::MenuItem actionItem(services::FileAction action, std::function<void()> activate) {
  using Action = services::FileAction;
  toolkit::MenuItem item;
  item.activate = std::move(activate);
  const auto named = [&item](const char* label, const char* icon) {
    item.label = label;
    item.icon = icon;
  };
  switch (action) {
    case Action::Open:
      named("Open", "action/open");
      break;
    case Action::OpenWith:
      named("Open with", "action/open-with");
      break;
    case Action::Locate:
      named("Show in folder", "action/reveal-in-folder");
      break;
    case Action::Select:
      named("Select", "action/check");
      break;
    case Action::SelectAll:
      named("Select all", "action/select-all");
      break;
    case Action::Cut:
      named("Cut", "action/cut");
      break;
    case Action::Copy:
      named("Copy", "action/copy");
      break;
    case Action::Paste:
      named("Paste", "action/paste");
      break;
    case Action::Duplicate:
      named("Duplicate", "action/duplicate");
      break;
    case Action::Rename:
      named("Rename", "action/rename");
      break;
    case Action::CopyTo:
      named("Copy to\u2026", "action/copy");
      break;
    case Action::MoveTo:
      named("Move to\u2026", "action/move");
      break;
    case Action::Trash:
      named("Move to Trash", "action/delete");
      break;
    case Action::Delete:
      named("Delete permanently", "action/delete-permanently");
      item.destructive = true;
      break;
    case Action::Restore:
      named("Restore", "action/restore-from-trash");
      break;
    case Action::EmptyTrash:
      named("Empty Trash", "action/empty-trash");
      item.destructive = true;
      break;
    case Action::NewFolder:
      named("New folder", "action/new-folder");
      break;
    case Action::NewFile:
      named("New file", "action/new-file");
      break;
    case Action::Properties:
      named("Properties", "action/info");
      break;
  }
  return item;
}

FileMenu& FileMenu::add(services::FileAction action, std::function<void()> activate) {
  if (services::applies(action, context_)) {
    items_.push_back(actionItem(action, std::move(activate)));
  }
  return *this;
}

FileMenu& FileMenu::add(services::FileAction action, std::vector<toolkit::MenuItem> submenu) {
  if (services::applies(action, context_) && !submenu.empty()) {
    toolkit::MenuItem item = actionItem(action);
    item.submenu = std::move(submenu);
    items_.push_back(std::move(item));
  }
  return *this;
}

FileMenu& FileMenu::item(toolkit::MenuItem item) {
  items_.push_back(std::move(item));
  return *this;
}

FileMenu& FileMenu::separator() {
  items_.push_back(toolkit::menuSeparator());
  return *this;
}

}  // namespace veyrune::interface
