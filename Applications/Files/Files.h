// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Files: places, folders and what is done with them. It shows what the file
// services have and asks them to change it; the operations, their progress and
// their questions are theirs, and go on without it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Applications/Files/Components/Thumbnails.h"
#include "Applications/Files/Screens/Screen.h"
#include "Foundation/FileSelection.h"
#include "Foundation/MainLoop.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Menu.h"
#include "Interface/Components/NameEditor.h"
#include "Interface/Components/Transfers/ConflictWatch.h"
#include "Interface/Components/Transfers/FileCommands.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/View.h"
#include "Services/Applications/Applications.h"
#include "Services/Configuration/Preferences.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/FileOperations.h"
#include "Services/Storage/Volumes.h"

namespace veyrune::files {

// What the application's screens use, and the window provides.
struct Environment {
  foundation::MainLoop& loop;
  services::Applications& applications;
  services::FileOperations& operations;
  services::Volumes& volumes;
  services::Preferences& preferences;
  interface::Images& images;
  toolkit::Dialogs& dialogs;
  toolkit::Menus& menus;
  toolkit::NameEditor& names;
  std::function<void(const std::string&)> message;
  std::function<void(const foundation::FileSelection&)> setClipboard;
  std::function<void(const std::string& entryId, const std::vector<std::string>& uris)> openWith;
};

// Choosing where to copy or move to.
struct Picking {
  services::OperationType type = services::OperationType::Copy;
  std::vector<std::string> uris;
  std::size_t depth = 0;  // of the screen to return to
};

// How folders are listed, kept between runs.
struct ViewChoice {
  services::SortKey sort = services::SortKey::Name;
  bool ascending = true;
  bool grid = false;
  bool previews = false;  // images show their own picture
};

class FilesApp final : public toolkit::View {
 public:
  // settings is Files' own small file for the view's choices.
  FilesApp(Environment environment, std::string settings);
  ~FilesApp() override;

  // Shows what a start, or a later request, asked for: a folder, a file, which
  // shows the folder around it, "trash:", "recent:", "transfers:", or
  // "properties:" or "reveal:" and a URI; empty keeps what is shown, the places
  // at first. It appears at once, as the destination, not as a way travelled to
  // it.
  void open(const std::string& destination);
  // Calls done once what is shown has been read.
  void whenReady(std::function<void()> done);

  Environment& environment() { return environment_; }
  interface::FileCommands& commands() { return *commands_; }
  Thumbnails& thumbnails() { return thumbnails_; }

  void showFolder(const std::string& uri);
  void showPlaces();
  void showTrash();
  void showRecent();
  void showTransfers();
  void showProperties(const std::string& uri);
  // The folder around an item, with the item scrolled to and marked.
  void reveal(const std::string& uri);
  // The screen before; false at the first.
  bool pop();

  // The places and folders then pick where uris are copied or moved to.
  void pick(services::OperationType type, std::vector<std::string> uris);
  void confirmPick(const std::string& folder);
  void cancelPick();
  const std::optional<Picking>& picking() const { return picking_; }

  const std::optional<foundation::FileSelection>& clipboard() const { return clipboard_; }
  void setClipboard(std::optional<foundation::FileSelection> clipboard);
  void putOnClipboard(bool cut, const std::vector<std::string>& uris);

  const ViewChoice& view() const { return view_; }
  void setView(const ViewChoice& view);
  bool showHidden() const { return environment_.preferences.state().showHidden; }

  void ask(std::uint64_t operation);

  bool handleKey(const toolkit::KeyEvent& event) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  struct Entry {
    Screen* screen = nullptr;
    std::unique_ptr<toolkit::View> held;
  };
  void descend(std::unique_ptr<Screen> screen, toolkit::Transition transition);
  void back(std::size_t depth, toolkit::Transition transition = toolkit::Transition::Back);
  // The screen of a destination; null if it names none.
  std::unique_ptr<Screen> screenFor(const std::string& destination);
  void keep(std::unique_ptr<toolkit::View> left);
  Screen* current() const;
  void updateScreens();

  Environment environment_;
  std::string settings_;
  ViewChoice view_;
  Thumbnails thumbnails_;
  std::set<std::uint64_t> started_;
  std::unique_ptr<interface::FileCommands> commands_;
  std::unique_ptr<interface::ConflictWatch> conflicts_;
  std::optional<Picking> picking_;
  std::optional<foundation::FileSelection> clipboard_;
  toolkit::ScreenStack* stack_ = nullptr;
  std::vector<Entry> history_;
  services::Subscription preferencesChanged_;
};

}  // namespace veyrune::files
