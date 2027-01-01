// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Foundation/FileSelection.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Transfers/FileCommands.h"
#include "Interface/Toolkit/View.h"
#include "Services/Storage/Folder.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
class Label;
class Panel;
}  // namespace veyrune::toolkit

namespace veyrune::interface {

// The application grid over the wallpaper: Settings, Terminal and the installed
// graphical applications of the desktop entry standard, followed by the files
// and folders of the home screen folder, which is the XDG desktop directory.
class Home final : public toolkit::View {
 public:
  static constexpr int kColumns = 4;
  static constexpr float kRowHeight = 100;

  // What home needs to show and act on files.
  struct Files {
    FileCommands* commands = nullptr;
    // The files on the clipboard, if any.
    std::function<const std::optional<foundation::FileSelection>&()> clipboard;
    std::function<void(const foundation::FileSelection&)> setClipboard;
  };

  // An application on home: its icon and, on the page shown, where the icon is.
  struct Tile {
    std::string id;  // of the desktop entry
    std::string name;
    std::string startupClass;
    sk_sp<SkImage> icon;
    SkIRect area = SkIRect::MakeEmpty();  // in surface coordinates
  };

  Home(Context& context, float topInset, float bottomInset,
       std::function<void(const std::string&)> open, Files files);

  // Reads the applications and their icons again.
  void refresh();
  // Icons have a dark form.
  void appearanceChanged() override { refresh(); }

  // Only the applications, which windows go back to.
  std::vector<Tile> tiles() const;
  // While the compositor draws an icon on its way to or from its tile, home
  // does not. name is the entry's, without ".desktop", or its startup class.
  void setIconHidden(const std::string& name, bool hidden);
  // Called when tiles, their icons or the page shown change.
  void setOnTiles(std::function<void()> callback) { tilesChanged_ = std::move(callback); }

  // Ends a selection of files; false when there is none.
  bool back();
  // The clipboard changed: what is cut is shown as pending.
  void clipboardChanged();

  bool intercept(const toolkit::TouchEvent& event) override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool contextRequested(SkPoint point) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  class FileTile;
  struct Entry {
    std::string id;
    std::string name;
    std::string icon;
    std::string startupClass;
    bool operator==(const Entry&) const = default;
  };

  void rebuild();
  void changed();
  bool hidden(const Entry& entry) const;
  void readFiles();
  void showSelection();
  // The marks of selection and pending cut on the file tiles.
  void markFiles();
  const services::FileEntry* file(const std::string& uri) const;
  void tapFile(const std::string& uri);
  void fileMenu(const std::string& uri);
  void emptyMenu();
  std::vector<std::string> selected() const;
  bool onTile(SkPoint local) const;
  // Watches a touch on empty space for a long press.
  void track(const toolkit::TouchEvent& event);

  Context& context_;
  float topInset_;
  float bottomInset_;
  std::function<void(const std::string&)> open_;
  Files files_;
  std::function<void()> tilesChanged_;
  std::vector<Entry> entries_;
  std::vector<services::FileEntry> fileEntries_;
  toolkit::Carousel* carousel_ = nullptr;
  toolkit::ScreenIndicator* dots_ = nullptr;
  toolkit::Panel* bar_ = nullptr;
  toolkit::Label* count_ = nullptr;
  std::map<std::string, toolkit::Button*> tiles_;  // applications, by entry id
  std::map<std::string, FileTile*> fileTiles_;     // by URI
  std::map<std::string, sk_sp<SkImage>> images_;
  std::map<std::string, ImageSlot> icons_;
  std::set<std::string> hidden_;  // names whose icon is drawn elsewhere
  std::set<std::string> chosen_;  // selected files
  bool selecting_ = false;
  std::optional<int> press_;  // a finger on empty space
  SkPoint pressAt_ = {0, 0};
  foundation::Source pressTimer_;
  int capacity_ = 0;
  bool outdated_ = true;
  std::unique_ptr<services::Folder> folder_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription subscription_;
  services::Subscription folderChanged_;
  services::Subscription preferencesChanged_;
};

}  // namespace veyrune::interface
