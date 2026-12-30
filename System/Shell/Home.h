// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Controls.h"
#include "Interface/Scrolling.h"
#include "Services/Applications.h"

namespace veyrune::shell {

// The installed applications in a grid, on as many pages as they need.
class HomeScreen final : public ui::Panel {
 public:
  static constexpr int kColumns = 4;
  static constexpr float kRowHeight = 104;

  HomeScreen();

  void setApplications(std::vector<services::ApplicationEntry> entries);
  // The icon of the application with this desktop file id.
  void setIcon(const std::string& id, sk_sp<SkImage> icon);
  void setOnLaunch(std::function<void(const std::string&)> callback) {
    launch_ = std::move(callback);
  }
  // A failure, shown below the grid; empty to remove it.
  void showMessage(std::string message);
  const std::string& message() const { return message_->text(); }

  ui::Pager& pager() { return *pager_; }
  // The tile of an application, or null.
  ui::Button* tile(const std::string& id) const;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  void rebuild();

  ui::Pager* pager_ = nullptr;
  ui::PageIndicator* dots_ = nullptr;
  ui::Label* message_ = nullptr;
  std::vector<services::ApplicationEntry> entries_;
  std::map<std::string, sk_sp<SkImage>> icons_;  // by id
  std::map<std::string, ui::Button*> tiles_;     // by id
  std::function<void(const std::string&)> launch_;
  int capacity_ = 0;  // of one page
  bool outdated_ = false;
};

}  // namespace veyrune::shell
