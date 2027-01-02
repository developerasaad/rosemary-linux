// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The files of one folder, the Trash or the recently used files: browsing,
// searching, selecting, naming and acting on them, dragging them and taking
// drops, and choosing a destination while a copy or move is being aimed. A tap
// opens, holding or a right click offers the menu of an item or of the place,
// and in a selection a tap marks.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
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
  // Scrolls to the item of a URI once it is listed, and marks it for a moment.
  void reveal(const std::string& uri);

  std::optional<toolkit::DragAction> dragOver(const toolkit::Drag& drag, SkPoint point) override;
  void dragLeft() override;
  void dropped(const toolkit::Drag& drag, SkPoint point) override;
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  // Where a drag would put its files, or which way it would go.
  struct Target {
    std::string key;     // one for each place that a drag can rest on
    std::string folder;  // the URI that takes the files
    bool item = false;   // a folder in the list
    bool trash = false;
    bool back = false;     // leads to the screen before, and takes nothing
    bool writable = true;  // the folder takes new files
  };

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
  void menuAt(std::size_t index, SkPoint point);
  void drag(std::size_t index, int touch);
  void beginSelection(std::set<std::string> selected);
  void endSelection();
  void selectAll();
  void toggle(const std::string& uri);

  // The menus, each of what applies now.
  void itemMenu(const std::string& uri, std::optional<SkPoint> point);
  void selectionMenu(std::optional<SkPoint> point, std::function<std::optional<SkRect>()> anchor,
                     toolkit::MenuPlacement placement);
  void placeMenu(std::optional<SkPoint> point);
  void overflowMenu();
  std::vector<toolkit::MenuItem> sortItems();
  toolkit::MenuItem previewsItem();
  void show(std::vector<toolkit::MenuItem> items, toolkit::MenuPlacement placement,
            std::function<std::optional<SkRect>()> anchor, std::optional<SkPoint> point,
            const std::string& key);

  // What the menus and keys do.
  void openEntry(const services::FileEntry& entry);
  void locate(const services::FileEntry& entry);
  void cutOrCopy(bool cut, const std::vector<std::string>& uris);
  void trash(const std::vector<services::FileEntry>& entries, bool permanently);
  void paste(const std::string& folder);

  // Naming in place: an item, or one that is made once it has its name.
  void rename(const services::FileEntry& entry);
  void create(bool folder);
  void editName(const services::FileEntry& entry, bool creating);
  void endNaming();
  // Shows the item being named as what it would be under the name typed so far.
  void previewName(const services::FileEntry& entry, const std::string& name);
  // The other names of the folder, for telling a name that is taken.
  std::vector<std::string> otherNames(const std::string& uri) const;
  void scrollInto(const std::string& uri);

  std::optional<Target> targetAt(SkPoint surface) const;
  // Opens what a drag rests on, as a folder, after a moment.
  void springTo(const std::optional<Target>& target);

  void startSearch();
  void endSearch();
  void search(const std::string& text);

  FilesApp& app_;
  services::Folder::Kind kind_;
  std::string uri_;
  std::unique_ptr<services::Folder> folder_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Linear* header_ = nullptr;
  toolkit::View* backButton_ = nullptr;    // of the header shown
  toolkit::SymbolButton* more_ = nullptr;  // of the header shown
  toolkit::ScrollView* crumbs_ = nullptr;
  std::vector<std::pair<toolkit::View*, std::string>> crumbViews_;  // and their URIs
  toolkit::TextField* search_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  toolkit::Linear* message_ = nullptr;
  FileList* list_ = nullptr;
  toolkit::Linear* bottom_ = nullptr;  // of choosing a destination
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
  // The item whose name is edited; the list stays as it is meanwhile.
  std::optional<std::string> naming_;
  std::string revealed_;  // to scroll to once it is listed
  foundation::Source markTimer_;
  std::set<std::string> dragged_;  // URIs of a drag from here
  std::uint64_t drags_ = 0;        // of which the latest set those marks
  std::string springKey_;          // what a drag rests on
  foundation::Source springTimer_;
  bool folderMarked_ = false;  // a drag would put its files into this folder
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription changed_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
