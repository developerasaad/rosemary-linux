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
#include "Interface/Components/Menu.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Transfers/FileActions.h"
#include "Interface/Components/Transfers/FileCommands.h"
#include "Interface/Toolkit/View.h"
#include "Services/Storage/Folder.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::toolkit {
class ContextArea;
class Label;
class Panel;
}  // namespace veyrune::toolkit

namespace veyrune::interface {

// The application grid over the wallpaper: Settings, Terminal, Trash and the
// installed graphical applications of the desktop entry standard, followed by the
// files and folders of the home screen folder, which is the XDG desktop
// directory. Files are acted on with the menus of Files; applications are only
// opened, and Trash emptied.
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
    // Shows a destination in Files, such as a folder's URI.
    std::function<void(const std::string&)> show;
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
  ~Home() override;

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

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  class FileTile;
  class Page;
  struct Entry {
    std::string id;
    std::string name;
    std::string icon;
    std::string startupClass;
    std::string destination;  // of a launcher that shows something in Files
    bool operator==(const Entry&) const = default;
  };

  void rebuild();
  void changed();
  bool hidden(const Entry& entry) const;
  bool trashFull() const;
  void readFiles();
  void showSelection();
  // The marks of selection and pending cut on the file tiles.
  void markFiles();
  const services::FileEntry* file(const std::string& uri) const;
  std::vector<services::FileEntry> selectedEntries() const;
  std::vector<std::string> selected() const;
  services::ActionContext actionContext(std::vector<services::FileEntry> items) const;
  void tapFile(const std::string& uri);
  void holdFile(const std::string& uri, SkPoint point);
  void beginSelection(std::set<std::string> files);
  void fileMenu(const std::string& uri, SkPoint point);
  void selectionMenu(const std::string& at, SkPoint point);
  void emptyMenu(SkPoint point);
  void trashMenu(const std::string& id, SkPoint point);
  void show(std::vector<toolkit::MenuItem> items, std::function<std::optional<SkRect>()> anchor,
            SkPoint point, const std::string& key);
  std::function<std::optional<SkRect>()> fileAnchor(const std::string& uri) const;
  void trash(const std::vector<services::FileEntry>& entries, bool permanently);
  // Whether a point of the surface is on no tile or bar.
  bool emptyAt(SkPoint surface) const;

  Context& context_;
  float topInset_;
  float bottomInset_;
  std::function<void(const std::string&)> open_;
  Files files_;
  std::function<void()> tilesChanged_;
  std::vector<Entry> entries_;
  std::vector<services::FileEntry> fileEntries_;
  toolkit::ContextArea* area_ = nullptr;
  toolkit::Carousel* carousel_ = nullptr;
  toolkit::ScreenIndicator* dots_ = nullptr;
  toolkit::Panel* bar_ = nullptr;
  toolkit::Label* count_ = nullptr;
  toolkit::Button* cut_ = nullptr;
  toolkit::Button* copy_ = nullptr;
  toolkit::Button* remove_ = nullptr;
  std::map<std::string, toolkit::Button*> tiles_;  // applications, by entry id
  std::map<std::string, FileTile*> fileTiles_;     // by URI
  std::map<std::string, sk_sp<SkImage>> images_;
  std::map<std::string, ImageSlot> icons_;
  sk_sp<SkImage> link_;  // the emblem of a symbolic link
  ImageSlot linkSlot_;
  std::set<std::string> hidden_;  // names whose icon is drawn elsewhere
  std::set<std::string> chosen_;  // selected files
  bool selecting_ = false;
  int capacity_ = 0;
  bool outdated_ = true;
  bool shownFull_ = false;  // the Trash icon shown
  std::unique_ptr<services::Folder> folder_;
  std::unique_ptr<services::Folder> trash_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
  services::Subscription subscription_;
  services::Subscription folderChanged_;
  services::Subscription trashChanged_;
  services::Subscription preferencesChanged_;
};

}  // namespace veyrune::interface
