// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The files of one folder, the Trash or the recently used files: browsing,
// searching, selecting and acting on them, and choosing a destination while a
// copy or move is being aimed.

#pragma once

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Applications/Files/Screens/Screen.h"
#include "Foundation/Gio.h"
#include "Foundation/MainLoop.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/Folder.h"

namespace veyrune::toolkit {
class Label;
class Linear;
class ScrollView;
class TextField;
}  // namespace veyrune::toolkit

namespace veyrune::files {

class FileList;
class FilesApp;
class ToolButton;

class FolderScreen final : public Screen {
 public:
  FolderScreen(FilesApp& app, services::Folder::Kind kind, std::string uri);
  ~FolderScreen() override;

  std::string uri() const override { return uri_; }
  bool back() override;
  void update() override;
  bool handleShortcut(const toolkit::KeyEvent& event) override;
  bool contextRequested(SkPoint point) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  void refresh();
  void showHeader();
  void showCrumbs();
  void showBottom();
  std::string title() const;
  bool writable() const;
  std::vector<services::FileEntry> selectedEntries() const;
  std::vector<std::string> selectedUris() const;
  void tap(std::size_t index);
  void hold(std::size_t index);
  void endSelection();
  void selectAll();
  void folderMenu();
  void selectionMenu();
  void sortMenu();
  void trashedMenu(const services::FileEntry& entry);
  void trashSelected(bool permanently);
  void paste();
  void startSearch();
  void endSearch();
  void search(const std::string& text);

  FilesApp& app_;
  services::Folder::Kind kind_;
  std::string uri_;
  std::unique_ptr<services::Folder> folder_;
  toolkit::Linear* column_ = nullptr;
  toolkit::Linear* header_ = nullptr;
  toolkit::ScrollView* crumbs_ = nullptr;
  toolkit::TextField* search_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  toolkit::Linear* message_ = nullptr;
  FileList* list_ = nullptr;
  toolkit::Linear* bottom_ = nullptr;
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
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription changed_;
  services::Cancellable cancellable_;  // last: cancels before the rest goes
};

}  // namespace veyrune::files
