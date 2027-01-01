// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The menu items of file actions, named and drawn the same wherever they are
// offered, and offered only where they apply.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Interface/Components/Menu.h"
#include "Interface/Toolkit/Drag.h"
#include "Services/Storage/Actions.h"

namespace veyrune::interface {

// What dragging these files carries: their URIs, and their paths as text. They
// may be moved if every one of them may be removed.
toolkit::DragContent fileDrag(const std::vector<services::FileEntry>& entries);

// The local files that a drag carries; none until its data is read, or if it is
// not of local files only.
std::vector<std::string> droppedFiles(const toolkit::Drag& drag);

// The name and symbol of an action.
toolkit::MenuItem actionItem(services::FileAction action, std::function<void()> activate = {});

// A menu of the actions that apply to a context, in the order they are added.
class FileMenu {
 public:
  explicit FileMenu(services::ActionContext context) : context_(std::move(context)) {}

  // Added only if the action applies.
  FileMenu& add(services::FileAction action, std::function<void()> activate);
  // A submenu under the action's name, if it applies and has items.
  FileMenu& add(services::FileAction action, std::vector<toolkit::MenuItem> submenu);
  // An item of the screen's own.
  FileMenu& item(toolkit::MenuItem item);
  FileMenu& separator();

  std::vector<toolkit::MenuItem> take() { return std::move(items_); }

 private:
  services::ActionContext context_;
  std::vector<toolkit::MenuItem> items_;
};

}  // namespace veyrune::interface
