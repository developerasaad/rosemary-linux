// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The files of one folder, the Trash or the recently used files: browsing,
// searching, selecting and acting on them, and choosing a destination while a
// copy or move is being aimed. A tap opens, a long press or right click offers
// the menu of an item or of the place, and in a selection a tap marks.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Applications/Files/Screens/Screen.h"
#include "Foundation/Gio.h"
#include "Foundation/MainLoop.h"
#include "Interface/Components/Menu.h"
#include "Interface/Components/Transfers/FileActions.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/Folder.h"

namespace veyrune::toolkit {
class Linear;
class ScrollView;
class SymbolButton;
class TextField;
}  // namespace veyrune::toolkit

namespace veyrune::files {

class FileList;
class FilesApp;

class FolderScreen final : public Screen {
 public:
  FolderScreen(FilesApp& app, services::Folder::Kind kind, std::string uri);
  ~FolderScreen() override;

  std::string uri() const override { return uri_; }
  std::string destination() const override;
  void whenReady(std::function<void()> done) override;
  bool back() override;
  void update() override;
  bool handleShortcut(const toolkit::KeyEvent& event) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  void refresh();
  void showHeader();
  void showCrumbs();
  void showBottom();
  std::string title() const;
  bool writable() const;
  services::Location location() const;
  // What actions of these items, or of the place for none, act on.
  services::ActionContext context(std::vector<services::FileEntry> items) const;
  std::vector<services::FileEntry> selectedEntries() const;
  std::vector<std::string> selectedUris() const;
  const services::FileEntry* entryOf(const std::string& uri) const;
  void tap(std::size_t index);
  void hold(std::size_t index, SkPoint point);
  void beginSelection(std::set<std::string> selected);
  void endSelection();
  void selectAll();
  void toggle(const std::string& uri);

  // The menus, each of what applies now.
  void itemMenu(const std::string& uri, std::optional<SkPoint> point);
  void selectionMenu(std::optional<SkPoint> point, std::function<std::optional<SkRect>()> anchor,
                     bool withButtons);
  // Without the buttons' actions when they stand in a bar of their own.
  std::vector<toolkit::MenuItem> selectionItems(bool withButtons);
  void placeMenu(std::optional<SkPoint> point);
  void overflowMenu();
  std::vector<toolkit::MenuItem> sortItems();
  toolkit::MenuItem previewsItem();
  void show(std::vector<toolkit::MenuItem> items, toolkit::MenuPlacement placement,
            std::function<std::optional<SkRect>()> anchor, std::optional<SkPoint> point,
            const std::string& key);

  // What the menus and keys do.
  void openEntry(const services::FileEntry& entry);
  void cutOrCopy(bool cut, const std::vector<std::string>& uris);
  void trash(const std::vector<services::FileEntry>& entries, bool permanently);
  void paste(const std::string& folder);

  void startSearch();
  void endSearch();
  void search(const std::string& text);

  FilesApp& app_;
  services::Folder::Kind kind_;
  std::string uri_;
  std::unique_ptr<services::Folder> folder_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Linear* header_ = nullptr;
  toolkit::SymbolButton* more_ = nullptr;  // of the header shown
  toolkit::ScrollView* crumbs_ = nullptr;
  toolkit::TextField* search_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  toolkit::Linear* message_ = nullptr;
  FileList* list_ = nullptr;
  toolkit::Linear* bottom_ = nullptr;
  toolkit::View* moreSelected_ = nullptr;  // the bar's, of the bar shown
  std::string shownHeader_;
  std::string shownBottom_;
  std::set<std::string> selected_;
  bool selecting_ = false;
  // The results of a search, while one runs.
  std::vector<services::FileEntry> results_;
  bool searching_ = false;
  bool found_ = false;  // results_ are of the text in the field
  std::uint64_t searchGeneration_ = 0;
  foundation::Source searchDelay_;
  std::function<void()> ready_;  // waiting for the first listing
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription changed_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
