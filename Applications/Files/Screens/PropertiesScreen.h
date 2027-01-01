// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What Linux records of a file: its place, kind, size, times, owner and
// permissions, and what its storage has left. A folder's contents are counted
// while the screen is open.

#pragma once

#include <memory>
#include <string>

#include "Applications/Files/Screens/Screen.h"
#include "Foundation/Gio.h"
#include "Services/Storage/Entry.h"

namespace veyrune::toolkit {
class GroupedList;
class Linear;
class ListRow;
}  // namespace veyrune::toolkit

namespace veyrune::files {

class FilesApp;

class PropertiesScreen final : public Screen {
 public:
  PropertiesScreen(FilesApp& app, const std::string& uri);
  std::string uri() const override { return {}; }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  void show(const services::FileDetails& details);
  toolkit::ListRow& field(toolkit::GroupedList& group, const std::string& name,
                          const std::string& value);

  FilesApp& app_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Linear* content_ = nullptr;
  toolkit::ListRow* size_ = nullptr;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
