// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The places Files starts from: the user's folders, recent files, Trash, the
// internal and removable storage, and the transfers under way. While a copy or
// move is aimed, only places that can receive it are offered.

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Applications/Files/Screens/Screen.h"
#include "Foundation/Gio.h"
#include "Foundation/MainLoop.h"
#include "Foundation/Signal.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Services/Storage/Folder.h"

namespace veyrune::toolkit {
class Linear;
class ListRow;
class ScrollView;
}  // namespace veyrune::toolkit

namespace veyrune::files {

class FilesApp;

class PlacesScreen final : public Screen {
 public:
  explicit PlacesScreen(FilesApp& app);

  std::string destination() const override { return "places:"; }
  void update() override { refresh(); }
  void appearanceChanged() override;
  // Once the storage, Trash and the free space have been read.
  void whenReady(std::function<void()> done) override;
  // Files dropped on a place go into it, and on Trash are moved there; a drag
  // resting on a place opens it.
  std::optional<toolkit::DragAction> dragOver(const toolkit::Drag& drag, SkPoint point) override;
  void dragLeft() override;
  void dropped(const toolkit::Drag& drag, SkPoint point) override;

 private:
  // A row that a drag can rest on.
  struct Spot {
    toolkit::ListRow* row = nullptr;
    std::string uri;
    bool trash = false;
    bool writable = false;  // takes drops
  };
  const Spot* spotAt(SkPoint surface) const;
  void springTo(const Spot* spot);

  void refresh();
  void measureSpace();
  void settle();
  toolkit::ListRow& row(toolkit::Linear& group, const std::string& title,
                        const std::string& subtitle, const std::string& icon);

  FilesApp& app_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Linear* header_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  services::Folder trash_;  // whether it holds anything shows on its row
  services::Subscription trashChanged_;
  std::string space_;      // what the internal storage has left
  bool measured_ = false;  // space_ has been asked for and answered
  std::function<void()> ready_;
  std::string transfers_;  // what the transfers row says
  std::map<std::string, interface::ImageSlot> slots_;
  std::map<std::string, toolkit::ListRow*> icons_;
  std::vector<Spot> spots_;
  std::string springKey_;
  foundation::Source springTimer_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription volumes_;
  services::Subscription operations_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
