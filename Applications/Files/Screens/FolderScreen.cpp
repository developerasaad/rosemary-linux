// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Screens/FolderScreen.h"

#include <glib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <deque>
#include <utility>

#include "Applications/Files/Components/FileList.h"
#include "Applications/Files/Files.h"
#include "Foundation/Handle.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/ContextArea.h"
#include "Interface/Components/DragPreview.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/NameEditor.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Skeleton.h"
#include "Interface/Components/SymbolButton.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "Services/Storage/Paths.h"

namespace veyrune::files {
namespace {

constexpr float kHeaderHeight = 56;
constexpr auto kSearchDelay = std::chrono::milliseconds(300);
constexpr std::size_t kMostResults = 500;
constexpr std::size_t kMostSearched = 50000;
// A drag that rests on a folder, a crumb or Back for this long goes there.
constexpr std::chrono::milliseconds kSpringWait{700};
// How long a revealed item is marked.
constexpr std::chrono::milliseconds kMarkTime{1500};
// An item being named that is not made yet.
constexpr const char* kNewItem = "veyrune-new:";

// Names containing text, below a folder. Links are not followed, and hidden
// folders are only searched when they are shown.
std::vector<services::FileEntry> searchBelow(const std::string& folder, const std::string& text,
                                             bool hidden) {
  const foundation::GCharPtr wanted(g_utf8_casefold(text.c_str(), -1));
  std::vector<services::FileEntry> found;
  std::deque<std::string> pending = {folder};
  std::size_t searched = 0;
  while (!pending.empty() && found.size() < kMostResults && searched < kMostSearched) {
    const services::FolderContents contents = services::listFolder(pending.front());
    pending.pop_front();
    for (const services::FileEntry& entry : contents.entries) {
      if (entry.hidden && !hidden) {
        continue;
      }
      ++searched;
      const foundation::GCharPtr name(g_utf8_casefold(entry.name.c_str(), -1));
      if (g_strstr_len(name.get(), -1, wanted.get()) != nullptr && found.size() < kMostResults) {
        found.push_back(entry);
      }
      if (entry.folder && !entry.link) {
        pending.push_back(entry.uri);
      }
    }
  }
  return found;
}

// The folder around a file, as it is shown.
std::string around(const std::string& path) {
  const std::string parent = services::parentOf(path);
  const std::string home = g_get_home_dir();
  if (parent == home) {
    return "Home";
  }
  if (services::isWithin(parent, home)) {
    return services::shownName(parent.substr(home.size() + 1));
  }
  return services::shownName(parent);
}

}  // namespace

FolderScreen::FolderScreen(FilesApp& app, services::Folder::Kind kind, std::string uri)
    : app_(app), kind_(kind), uri_(std::move(uri)) {
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  header_ = &column_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 0.0F,
                                               toolkit::Insets::symmetric(4, 6));
  header_->setPreferredSize({0, kHeaderHeight});
  crumbs_ = &column_->emplace<toolkit::ScrollView>(toolkit::Axis::Horizontal);
  crumbs_->setPreferredSize({0, 44});
  search_ = &column_->emplace<toolkit::TextField>("Search this folder");
  search_->setVisible(false);
  search_->setOnChange([this](const std::string& text) {
    found_ = false;
    searchDelay_ = app_.environment().loop.after(kSearchDelay, [this, text] { search(text); });
    refresh();
  });
  search_->setOnSubmit([this] {
    searchDelay_.reset();
    search(search_->text());
  });
  // The empty space below the files offers what the place does.
  auto& area = column_->emplace<toolkit::ContextArea>(
      [this](SkPoint point) { placeMenu(point); },
      [this](SkPoint point) { return !list_->itemAt(point).has_value(); });
  area.setFlex(1);
  scroll_ = &area.setContent(std::make_unique<toolkit::ScrollView>());
  auto& content = scroll_->setContent(std::make_unique<toolkit::Linear>(
      toolkit::Axis::Vertical, 0.0F, toolkit::Insets{0, 0, 0, 24}));
  message_ = &content.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F,
                                               toolkit::Insets::symmetric(24, 24));
  list_ = &content.emplace<FileList>(
      app_.environment().images, app_.thumbnails(),
      FileList::Callbacks{
          .tap = [this](std::size_t index) { tap(index); },
          .menu = [this](std::size_t index, SkPoint point) { menuAt(index, point); },
          .drag = [this](std::size_t index, int touch) { drag(index, touch); }});
  app_.thumbnails().setOnReady(this, [this] { list_->invalidate(); });
  bottom_ = &column_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 8.0F,
                                               toolkit::Insets::symmetric(12, 8));
  folder_ = std::make_unique<services::Folder>(app_.environment().loop, kind_, uri_);
  changed_ = folder_->changed().connect([this] {
    if (searching_ && !search_->text().empty()) {
      searchDelay_ =
          app_.environment().loop.after(kSearchDelay, [this] { search(search_->text()); });
    }
    refresh();
    if (const auto ready = std::exchange(ready_, nullptr)) {
      ready();
    }
  });
  showCrumbs();
  refresh();
}

FolderScreen::~FolderScreen() { app_.thumbnails().forget(this); }

void FolderScreen::layoutChildren(const toolkit::Appearance& appearance) {
  ScreenPanel::layoutChildren(appearance);
  // Kept in sight as the keyboard takes room.
  if (naming_) {
    scrollInto(*naming_);
  } else if (!revealed_.empty() && entryOf(revealed_)) {
    scrollInto(revealed_);
    list_->setDropTarget(revealed_);
    markTimer_ = app_.environment().loop.after(kMarkTime, [this] {
      markTimer_.reset();
      list_->setDropTarget({});
    });
    revealed_.clear();
  }
}

std::string FolderScreen::destination() const {
  switch (kind_) {
    case services::Folder::Kind::Trash:
      return "trash:";
    case services::Folder::Kind::Recent:
      return "recent:";
    case services::Folder::Kind::Directory:
      break;
  }
  return uri_;
}

void FolderScreen::whenReady(std::function<void()> done) {
  if (folder_->contents()) {
    done();
  } else {
    ready_ = std::move(done);
  }
}

std::string FolderScreen::title() const {
  switch (kind_) {
    case services::Folder::Kind::Trash:
      return "Trash";
    case services::Folder::Kind::Recent:
      return "Recent";
    case services::Folder::Kind::Directory:
      break;
  }
  const std::string path = services::pathFromUri(uri_).value_or("/");
  if (path == "/") {
    return "Internal storage";
  }
  if (path == g_get_home_dir()) {
    return "Home";
  }
  return services::shownName(services::nameOf(path));
}

bool FolderScreen::writable() const {
  return kind_ == services::Folder::Kind::Directory && folder_->contents() &&
         folder_->contents()->canWrite;
}

services::Location FolderScreen::location() const {
  if (kind_ == services::Folder::Kind::Trash) {
    return services::Location::Trash;
  }
  if (kind_ == services::Folder::Kind::Recent) {
    return services::Location::Recent;
  }
  return searching_ && !search_->text().empty() ? services::Location::Search
                                                : services::Location::Folder;
}

services::ActionContext FolderScreen::context(std::vector<services::FileEntry> items) const {
  const std::optional<services::FolderContents>& contents = folder_->contents();
  return {.location = location(),
          .items = std::move(items),
          .writable = writable(),
          .clipboard = app_.clipboard() && !app_.clipboard()->uris.empty(),
          .picking = app_.picking().has_value(),
          .trashEmpty = !contents || contents->entries.empty(),
          .listed = !list_->entries().empty(),
          .folder = uri_,
          .clipboardUris = app_.clipboard() ? app_.clipboard()->uris : std::vector<std::string>(),
          .clipboardCut = app_.clipboard() && app_.clipboard()->cut};
}

void FolderScreen::update() {
  // A new screen below may have replaced the callback.
  app_.thumbnails().setOnReady(this, [this] { list_->invalidate(); });
  refresh();
}

void FolderScreen::refresh() {
  std::vector<services::FileEntry> entries;
  const std::optional<services::FolderContents>& contents = folder_->contents();
  if (naming_) {
    // The list stays as it is while a name is edited, unless the item is gone.
    const std::vector<services::FileEntry>* listed = searching_ && !search_->text().empty()
                                                         ? &results_
                                                     : contents ? &contents->entries
                                                                : nullptr;
    if (*naming_ != kNewItem && listed &&
        std::none_of(listed->begin(), listed->end(),
                     [this](const services::FileEntry& each) { return each.uri == *naming_; })) {
      app_.environment().message("It was renamed or removed");
      app_.environment().names.cancel();
    }
    return;
  }
  if (searching_ && !search_->text().empty()) {
    entries = results_;
  } else if (contents) {
    if (kind_ == services::Folder::Kind::Directory) {
      entries = services::arranged(contents->entries, {.key = app_.view().sort,
                                                       .ascending = app_.view().ascending,
                                                       .showHidden = app_.showHidden()});
    } else {
      // Newest first, as recorded.
      entries = contents->entries;
    }
  }
  // Destinations are folders.
  if (app_.picking()) {
    std::erase_if(entries, [](const services::FileEntry& entry) { return !entry.folder; });
  }
  // Items that went are not selected any more; with none left the selection
  // ends.
  const bool chose = !selected_.empty();
  std::erase_if(selected_, [&entries](const std::string& uri) {
    return std::none_of(entries.begin(), entries.end(),
                        [&uri](const services::FileEntry& entry) { return entry.uri == uri; });
  });
  if (selecting_ && chose && selected_.empty()) {
    selecting_ = false;
  }

  message_->clearChildren();
  std::string why;
  if (!contents) {
    message_->emplace<toolkit::Skeleton>(6);
  } else if (!contents->error.empty()) {
    why = contents->error;
  } else if (searching_ && !search_->text().empty() && !found_) {
    why = "Searching\u2026";
  } else if (entries.empty()) {
    why = searching_ && !search_->text().empty()    ? "No results"
          : kind_ == services::Folder::Kind::Trash  ? "Trash is empty"
          : kind_ == services::Folder::Kind::Recent ? "No recent files"
          : app_.picking()                          ? "No folders here"
                                                    : "This folder is empty";
  }
  if (!why.empty()) {
    auto& label = message_->emplace<toolkit::Label>(why, toolkit::TextRole::Label,
                                                    toolkit::ColorRole::TextSecondary);
    label.setAlignment(toolkit::TextAlignment::Center);
    label.setMaxLines(4);
  }
  message_->setVisible(!message_->children().empty());

  if (kind_ == services::Folder::Kind::Trash) {
    list_->setSubtitle([](const services::FileEntry& entry) {
      return "Was in " + (entry.original.empty() ? std::string("?") : around(entry.original));
    });
  } else if (kind_ == services::Folder::Kind::Recent || searching_) {
    list_->setSubtitle([](const services::FileEntry& entry) {
      return around(services::pathFromUri(entry.uri).value_or("/"));
    });
  } else {
    list_->setSubtitle({});
  }
  list_->setEntries(std::move(entries), app_.view().grid);
  list_->setSelection(selected_, selecting_);
  std::set<std::string> cut;
  if (app_.clipboard() && app_.clipboard()->cut) {
    cut.insert(app_.clipboard()->uris.begin(), app_.clipboard()->uris.end());
  }
  list_->setCut(std::move(cut));
  list_->setPreviews(app_.view().previews);
  showHeader();
  showBottom();
  requestLayout();
}

void FolderScreen::showHeader() {
  const std::string key = std::string(selecting_ ? "s" : "b") + std::to_string(selected_.size()) +
                          (app_.view().grid ? "g" : "l") +
                          (app_.picking() ? (writable() ? "pw" : "p") : "") +
                          (searching_ ? "f" : "");
  if (key == shownHeader_) {
    return;
  }
  shownHeader_ = key;
  more_ = nullptr;
  backButton_ = nullptr;
  header_->clearChildren();
  interface::Images& images = app_.environment().images;
  if (selecting_) {
    auto& close =
        header_->emplace<toolkit::SymbolButton>(images, "action/close", "Clear selection");
    close.setOnClick([this] { endSelection(); });
  } else {
    auto& previous = header_->emplace<toolkit::SymbolButton>(images, "action/back", "Back");
    previous.setOnClick([this] {
      if (!this->back()) {
        app_.pop();
      }
    });
    backButton_ = &previous;
  }
  const std::string heading = !selecting_         ? title()
                              : selected_.empty() ? std::string("Select items")
                                                  : std::to_string(selected_.size()) + " selected";
  auto& label = header_->emplace<toolkit::Label>(heading, toolkit::TextRole::Headline);
  label.setFlex(1);
  label.setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  if (selecting_) {
    auto& all = header_->emplace<toolkit::SymbolButton>(images, "action/select-all", "Select all");
    all.setOnClick([this] { selectAll(); });
    // Everything that acts on the selection.
    more_ = &header_->emplace<toolkit::SymbolButton>(images, "action/more", "More");
    more_->setOnClick([this] {
      selectionMenu(
          std::nullopt,
          [this]() -> std::optional<SkRect> {
            return more_ ? std::optional(more_->boundsInSurface()) : std::nullopt;
          },
          toolkit::MenuPlacement::Overflow);
    });
    return;
  }
  if (kind_ == services::Folder::Kind::Directory && !app_.picking()) {
    auto& find = header_->emplace<toolkit::SymbolButton>(images, "action/search", "Search");
    find.setOnClick([this] {
      if (searching_) {
        endSearch();
      } else {
        startSearch();
      }
    });
  }
  auto& view = header_->emplace<toolkit::SymbolButton>(
      images, app_.view().grid ? "action/view-list" : "action/view-grid",
      app_.view().grid ? "Show as list" : "Show as grid");
  view.setOnClick([this] {
    ViewChoice next = app_.view();
    next.grid = !next.grid;
    app_.setView(next);
  });
  more_ = &header_->emplace<toolkit::SymbolButton>(images, "action/more", "More");
  more_->setOnClick([this] { overflowMenu(); });
  // While a destination is chosen there is only a folder to make in it.
  more_->setVisible(!app_.picking() || writable());
}

void FolderScreen::showCrumbs() {
  crumbs_->setVisible(kind_ == services::Folder::Kind::Directory);
  if (kind_ != services::Folder::Kind::Directory) {
    return;
  }
  const std::string path = services::pathFromUri(uri_).value_or("/");
  const std::string home = g_get_home_dir();
  std::vector<std::pair<std::string, std::string>> crumbs;  // name, path
  std::string at = path;
  while (at != "/" && at != home) {
    crumbs.emplace_back(services::shownName(services::nameOf(at)), at);
    at = services::parentOf(at);
  }
  crumbs.emplace_back(at == home ? "Home" : "Internal storage", at);
  std::reverse(crumbs.begin(), crumbs.end());
  crumbViews_.clear();
  auto& row = crumbs_->setContent(std::make_unique<toolkit::Linear>(
      toolkit::Axis::Horizontal, 0.0F, toolkit::Insets::symmetric(8, 0)));
  for (std::size_t i = 0; i < crumbs.size(); ++i) {
    if (i > 0) {
      auto& mark = row.emplace<toolkit::Label>("\u203A", toolkit::TextRole::Label,
                                               toolkit::ColorRole::TextSecondary);
      mark.setAlign(toolkit::Align::Center, toolkit::Align::Center);
    }
    const bool current = i + 1 == crumbs.size();
    auto& crumb = row.emplace<toolkit::Button>(crumbs[i].first, toolkit::ButtonStyle::Plain);
    crumb.setEnabled(!current);
    crumb.setOnClick(
        [this, target = crumbs[i].second] { app_.showFolder(services::uriFromPath(target)); });
    crumbViews_.emplace_back(&crumb, services::uriFromPath(crumbs[i].second));
  }
}

// Choosing a destination confirms or gives it up here; everything else is in the
// menus.
void FolderScreen::showBottom() {
  const std::string key =
      app_.picking() ? std::string("p") + (writable() ? "w" : "") : std::string();
  if (key == shownBottom_) {
    return;
  }
  shownBottom_ = key;
  bottom_->clearChildren();
  bottom_->setVisible(!key.empty());
  if (key.empty()) {
    return;
  }
  const auto button = [this](const std::string& name, toolkit::ButtonStyle style,
                             std::function<void()> act) -> toolkit::Button& {
    auto& added = bottom_->emplace<toolkit::Button>(name, style);
    added.setFlex(1);
    added.setOnClick(std::move(act));
    return added;
  };
  button("Cancel", toolkit::ButtonStyle::Tonal, [this] { app_.cancelPick(); });
  const bool move = app_.picking()->type == services::OperationType::Move;
  button(move ? "Move here" : "Copy here", toolkit::ButtonStyle::Filled, [this] {
    app_.confirmPick(uri_);
  }).setEnabled(writable());
}

std::vector<services::FileEntry> FolderScreen::selectedEntries() const {
  std::vector<services::FileEntry> chosen;
  for (const services::FileEntry& entry : list_->entries()) {
    if (selected_.contains(entry.uri)) {
      chosen.push_back(entry);
    }
  }
  return chosen;
}

std::vector<std::string> FolderScreen::selectedUris() const {
  std::vector<std::string> uris;
  for (const services::FileEntry& entry : selectedEntries()) {
    uris.push_back(entry.uri);
  }
  return uris;
}

const services::FileEntry* FolderScreen::entryOf(const std::string& uri) const {
  for (const services::FileEntry& entry : list_->entries()) {
    if (entry.uri == uri) {
      return &entry;
    }
  }
  return nullptr;
}

void FolderScreen::tap(std::size_t index) {
  if (index >= list_->entries().size()) {
    return;
  }
  const services::FileEntry entry = list_->entries()[index];
  if (selecting_) {
    toggle(entry.uri);
    return;
  }
  if (kind_ == services::Folder::Kind::Trash) {
    // Nothing in Trash opens; what can be done with it is offered instead.
    itemMenu(entry.uri, std::nullopt);
    return;
  }
  openEntry(entry);
}

void FolderScreen::menuAt(std::size_t index, SkPoint point) {
  if (app_.picking() || index >= list_->entries().size()) {
    return;
  }
  const std::string uri = list_->entries()[index].uri;
  if (!selecting_) {
    itemMenu(uri, point);
  } else if (selected_.contains(uri)) {
    selectionMenu(
        point, [this, uri] { return list_->itemRect(uri); }, toolkit::MenuPlacement::Context);
  } else {
    // Marked first, so that a menu never acts on more than it shows.
    toggle(uri);
  }
}

void FolderScreen::drag(std::size_t index, int touch) {
  // Trash is left by restoring, and a destination is chosen with taps.
  if (app_.picking() || kind_ == services::Folder::Kind::Trash ||
      index >= list_->entries().size()) {
    return;
  }
  const services::FileEntry entry = list_->entries()[index];
  const std::vector<services::FileEntry> chosen = selecting_ && selected_.contains(entry.uri)
                                                      ? selectedEntries()
                                                      : std::vector<services::FileEntry>{entry};
  toolkit::DragContent content = interface::fileDrag(chosen);
  toolkit::setItemPreview(content, list_->iconOf(index), chosen.size(), appearance());
  dragged_.clear();
  for (const services::FileEntry& each : chosen) {
    dragged_.insert(each.uri);
  }
  list_->setDragged(dragged_);
  // A drag that this one replaces ends after the marks for this one are set.
  content.ended = [this, alive = std::weak_ptr<const bool>(alive_), drag = ++drags_] {
    if (!alive.expired() && drag == drags_) {
      dragged_.clear();
      list_->setDragged({});
    }
  };
  if (toolkit::ViewHost* target = host()) {
    target->startDrag(*list_, touch, std::move(content));
  }
}

void FolderScreen::toggle(const std::string& uri) {
  if (!selected_.erase(uri)) {
    selected_.insert(uri);
  }
  if (selected_.empty()) {
    selecting_ = false;
  }
  refresh();
}

void FolderScreen::beginSelection(std::set<std::string> selected) {
  selecting_ = true;
  selected_ = std::move(selected);
  refresh();
}

void FolderScreen::endSelection() {
  selecting_ = false;
  selected_.clear();
  refresh();
}

void FolderScreen::selectAll() {
  std::set<std::string> all;
  for (const services::FileEntry& entry : list_->entries()) {
    all.insert(entry.uri);
  }
  if (!all.empty()) {
    beginSelection(std::move(all));
  }
}

bool FolderScreen::back() {
  if (selecting_) {
    endSelection();
    return true;
  }
  if (searching_) {
    endSearch();
    return true;
  }
  return false;
}

void FolderScreen::openEntry(const services::FileEntry& entry) {
  if (entry.folder) {
    app_.showFolder(entry.uri);
  } else {
    app_.commands().open(entry);
  }
}

void FolderScreen::locate(const services::FileEntry& entry) {
  if (!entry.link) {
    app_.reveal(entry.uri);
    return;
  }
  services::runInThread<std::string>(
      cancellable_.get(),
      [path = services::pathFromUri(entry.uri).value_or(std::string())] {
        char real[PATH_MAX];
        return realpath(path.c_str(), real) ? std::string(real) : std::string();
      },
      [this](std::string& target) {
        if (target.empty()) {
          app_.environment().message("What it points to is gone");
        } else {
          app_.reveal(services::uriFromPath(target));
        }
      });
}

void FolderScreen::reveal(const std::string& uri) {
  revealed_ = uri;
  requestLayout();
}

void FolderScreen::rename(const services::FileEntry& entry) { editName(entry, false); }

void FolderScreen::create(bool folder) {
  if (!writable()) {
    return;
  }
  app_.environment().names.cancel();
  // Ending a selection lists the folder again, which would drop the placeholder.
  if (selecting_) {
    endSelection();
  }
  const services::FileEntry entry = services::draftEntry(
      kNewItem, services::unusedName(folder ? "New folder" : "New file.txt", otherNames(kNewItem)),
      folder);
  std::vector<services::FileEntry> entries = list_->entries();
  entries.push_back(entry);
  list_->setEntries(std::move(entries), app_.view().grid);
  message_->setVisible(false);
  editName(entry, true);
}

void FolderScreen::editName(const services::FileEntry& entry, bool creating) {
  toolkit::NameEditor& names = app_.environment().names;
  names.cancel();
  if (selecting_) {
    endSelection();
  }
  naming_ = entry.uri;
  list_->setEditing(entry.uri);
  const std::optional<services::FolderContents>& contents = folder_->contents();
  const std::weak_ptr<const bool> alive = alive_;
  names.edit(
      {.initial = entry.name,
       .selected = services::stemLength(entry.name, entry.folder),
       .centred = app_.view().grid,
       .problem =
           [taken = otherNames(entry.uri), windows = contents && contents->windowsNames](
               const std::string& name) { return services::nameProblem(name, taken, windows); },
       .commit =
           [this, alive, entry, creating](const std::string& name) {
             if (alive.expired()) {
               return;
             }
             const std::string path =
                 services::pathFromUri(creating ? uri_ : entry.uri).value_or(std::string());
             const std::string folder = creating ? path : services::parentOf(path);
             if (creating) {
               app_.commands().create(uri_, entry.folder, name);
             } else {
               app_.commands().rename(entry.uri, name);
             }
             // Shown where it now sorts once it is listed.
             revealed_ = services::uriFromPath(services::join(folder, name));
           },
       .commitUnchanged = creating,
       .ended =
           [this, alive] {
             if (!alive.expired()) {
               endNaming();
             }
           },
       .anchor = [this, alive]() -> std::optional<SkRect> {
         return alive.expired() || !naming_ ? std::nullopt : list_->nameRect(*naming_);
       },
       .changed =
           [this, alive, entry](const std::string& name) {
             if (!alive.expired()) {
               previewName(entry, name);
             }
           }});
  requestLayout();
}

void FolderScreen::previewName(const services::FileEntry& entry, const std::string& name) {
  std::vector<services::FileEntry> entries = list_->entries();
  const auto shown =
      std::find_if(entries.begin(), entries.end(),
                   [&entry](const services::FileEntry& each) { return each.uri == entry.uri; });
  // A name not yet typed says nothing of what the item will be.
  if (shown == entries.end() || name.empty()) {
    return;
  }
  services::FileEntry named = services::renamed(entry, name);
  shown->mime = std::move(named.mime);
  shown->icons = std::move(named.icons);
  list_->setEntries(std::move(entries), app_.view().grid);
}

void FolderScreen::endNaming() {
  naming_.reset();
  list_->setEditing({});
  refresh();
}

std::vector<std::string> FolderScreen::otherNames(const std::string& uri) const {
  // Recent and search list items of many folders: a name is taken only by one
  // beside the item.
  const auto beside = [](const std::string& item) {
    return services::parentOf(services::pathFromUri(item).value_or(std::string()));
  };
  const std::string folder =
      uri == kNewItem ? services::pathFromUri(uri_).value_or(std::string()) : beside(uri);
  std::vector<std::string> names;
  if (const std::optional<services::FolderContents>& contents = folder_->contents()) {
    for (const services::FileEntry& entry : contents->entries) {
      if (entry.uri != uri && (folder.empty() || beside(entry.uri) == folder)) {
        names.push_back(entry.name);
      }
    }
  }
  return names;
}

void FolderScreen::scrollInto(const std::string& uri) {
  const std::optional<SkRect> item = list_->itemRect(uri);
  if (!item) {
    return;
  }
  const SkRect view = scroll_->boundsInSurface();
  float by = std::max(item->bottom() - view.bottom(), 0.0F);
  if (item->top() - by < view.top()) {
    by = item->top() - view.top();
  }
  if (by != 0) {
    scroll_->scrollTo(scroll_->scrollOffset() + by, false);
  }
}

std::optional<FolderScreen::Target> FolderScreen::targetAt(SkPoint surface) const {
  const auto over = [surface](const toolkit::View* view) {
    return view && view->visible() && view->boundsInSurface().contains(surface.x(), surface.y());
  };
  if (over(backButton_)) {
    return Target{.key = "back", .folder = {}, .back = true};
  }
  if (over(crumbs_)) {
    for (const auto& [view, uri] : crumbViews_) {
      if (over(view)) {
        return Target{.key = uri, .folder = uri};
      }
    }
    return std::nullopt;
  }
  if (!over(scroll_)) {
    return std::nullopt;
  }
  if (const std::optional<std::size_t> index = list_->itemAt(surface)) {
    const services::FileEntry& entry = list_->entries()[*index];
    if (entry.folder && kind_ != services::Folder::Kind::Trash && !dragged_.contains(entry.uri)) {
      return Target{
          .key = entry.uri, .folder = entry.uri, .item = true, .writable = entry.canWrite};
    }
  }
  if (kind_ == services::Folder::Kind::Trash) {
    return Target{.key = "trash", .folder = {}, .trash = true};
  }
  if (kind_ == services::Folder::Kind::Directory && !(searching_ && !search_->text().empty())) {
    return Target{.key = uri_, .folder = uri_, .writable = writable()};
  }
  return std::nullopt;
}

void FolderScreen::springTo(const std::optional<Target>& target) {
  const bool leads =
      target && (target->back || (!target->folder.empty() && target->folder != uri_));
  const std::string key = leads ? target->key : std::string();
  if (key == springKey_) {
    return;
  }
  springKey_ = key;
  springTimer_.reset();
  if (key.empty()) {
    return;
  }
  springTimer_ = app_.environment().loop.after(
      kSpringWait, [this, back = target->back, folder = target->folder] {
        springTimer_.reset();
        // Last: each may replace this screen.
        if (back) {
          if (!this->back()) {
            app_.pop();
          }
        } else {
          app_.showFolder(folder);
        }
      });
}

std::optional<toolkit::DragAction> FolderScreen::dragOver(const toolkit::Drag& drag,
                                                          SkPoint point) {
  if (!drag.offers(toolkit::kFileDragType) && !drag.offers(toolkit::kUriDragType)) {
    return std::nullopt;
  }
  if (app_.picking() || naming_) {
    return toolkit::DragAction::None;
  }
  const std::optional<Target> target = targetAt(originInSurface() + point);
  springTo(target);
  toolkit::DragAction action = toolkit::DragAction::None;
  std::string marked;
  bool here = false;
  if (target && !target->back) {
    const bool movable = drag.offers(toolkit::kFileDragType) && drag.moveAllowed;
    action = movable ? toolkit::DragAction::Move : toolkit::DragAction::Copy;
    if (target->trash) {
      // A move would have another program delete what it dragged.
      action = movable ? toolkit::DragAction::Move : toolkit::DragAction::None;
    } else {
      // Once the files are known: not into themselves, and moving to where they
      // are does nothing.
      const std::vector<std::string> uris = interface::droppedFiles(drag);
      const bool pointless =
          !uris.empty() &&
          (!services::canPutInto(uris, target->folder) ||
           (action == toolkit::DragAction::Move && services::alreadyIn(uris, target->folder)));
      if (!target->writable || pointless) {
        action = toolkit::DragAction::None;
      }
    }
    if (action != toolkit::DragAction::None) {
      marked = target->item ? target->folder : std::string();
      here = !target->item;
    }
  }
  list_->setDropTarget(marked);
  if (here != folderMarked_) {
    folderMarked_ = here;
    invalidate();
  }
  return action;
}

void FolderScreen::dragLeft() {
  springKey_.clear();
  springTimer_.reset();
  list_->setDropTarget({});
  if (folderMarked_) {
    folderMarked_ = false;
    invalidate();
  }
}

void FolderScreen::dropped(const toolkit::Drag& drag, SkPoint point) {
  const std::optional<Target> target = targetAt(originInSurface() + point);
  const std::vector<std::string> uris = interface::droppedFiles(drag);
  dragLeft();
  if (!target || target->back) {
    return;
  }
  if (uris.empty()) {
    app_.environment().message("Only files on this device can be dropped here");
    return;
  }
  if (target->trash) {
    if (drag.offers(toolkit::kFileDragType) && drag.moveAllowed) {
      app_.commands().trash(uris);
    }
  } else {
    app_.commands().drop(uris, target->folder,
                         drag.offers(toolkit::kFileDragType) && drag.moveAllowed);
  }
}

void FolderScreen::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  Screen::paint(canvas, appearance);
  if (folderMarked_) {
    const SkPoint origin = originInSurface();
    const SkRect area = scroll_->boundsInSurface().makeOffset(-origin.x(), -origin.y());
    toolkit::strokeRect(canvas, area.makeInset(4, 2), appearance.metrics.radiusSmall,
                        appearance.color(toolkit::ColorRole::Accent), 2);
  }
}

void FolderScreen::cutOrCopy(bool cut, const std::vector<std::string>& uris) {
  app_.putOnClipboard(cut, uris);
}

void FolderScreen::trash(const std::vector<services::FileEntry>& entries, bool permanently) {
  std::vector<std::string> uris;
  for (const services::FileEntry& entry : entries) {
    uris.push_back(entry.uri);
  }
  if (uris.empty()) {
    return;
  }
  if (permanently) {
    app_.commands().remove(uris, interface::describeSelection(entries));
  } else {
    app_.commands().trash(uris);
  }
}

void FolderScreen::paste(const std::string& folder) {
  if (app_.clipboard()) {
    app_.commands().paste(*app_.clipboard(), folder);
  }
}

void FolderScreen::show(std::vector<toolkit::MenuItem> items, toolkit::MenuPlacement placement,
                        std::function<std::optional<SkRect>()> anchor, std::optional<SkPoint> point,
                        const std::string& key) {
  app_.environment().menus.show({.items = std::move(items),
                                 .placement = placement,
                                 .anchor = std::move(anchor),
                                 .point = point,
                                 .owner = std::weak_ptr<const void>(alive_),
                                 .key = key});
}

void FolderScreen::itemMenu(const std::string& uri, std::optional<SkPoint> point) {
  const services::FileEntry* found = entryOf(uri);
  if (!found) {
    return;
  }
  const services::FileEntry entry = *found;
  using Action = services::FileAction;
  const services::ActionContext acting = context({entry});
  interface::FileMenu menu(acting);
  if (app_.commands().canOpen(entry)) {
    menu.add(Action::Open, [this, entry] { openEntry(entry); });
  }
  menu.add(Action::OpenWith, app_.commands().openWithItems(entry));
  if (!entry.link) {
    menu.add(Action::Locate, [this, entry] { locate(entry); });
  } else if (services::applies(Action::Locate, acting)) {
    menu.item({.label = "Show original",
               .icon = "action/reveal-in-folder",
               .activate = [this, entry] { locate(entry); }});
  }
  menu.separator();
  menu.add(Action::Restore, [this, entry] { app_.commands().restore({entry.uri}); });
  menu.add(Action::Select, [this, entry] { beginSelection({entry.uri}); });
  menu.add(Action::Cut, [this, entry] { cutOrCopy(true, {entry.uri}); });
  menu.add(Action::Copy, [this, entry] { cutOrCopy(false, {entry.uri}); });
  menu.add(Action::Paste, [this, entry] { paste(entry.uri); });
  menu.add(Action::Duplicate, [this, entry] { app_.commands().duplicate({entry.uri}); });
  menu.add(Action::Rename, [this, entry] { rename(entry); });
  menu.add(Action::CopyTo,
           [this, entry] { app_.pick(services::OperationType::Copy, {entry.uri}); });
  menu.add(Action::MoveTo,
           [this, entry] { app_.pick(services::OperationType::Move, {entry.uri}); });
  menu.separator();
  menu.add(Action::Trash, [this, entry] { trash({entry}, false); });
  menu.add(Action::Delete, [this, entry] { trash({entry}, true); });
  menu.separator();
  menu.add(Action::Properties, [this, entry] { app_.showProperties(entry.uri); });
  show(
      menu.take(), toolkit::MenuPlacement::Context, [this, uri] { return list_->itemRect(uri); },
      point, "item " + uri);
}

void FolderScreen::selectionMenu(std::optional<SkPoint> point,
                                 std::function<std::optional<SkRect>()> anchor,
                                 toolkit::MenuPlacement placement) {
  const std::vector<services::FileEntry> chosen = selectedEntries();
  if (chosen.empty()) {
    return;
  }
  using Action = services::FileAction;
  std::vector<std::string> uris;
  for (const services::FileEntry& entry : chosen) {
    uris.push_back(entry.uri);
  }
  interface::FileMenu menu(context(chosen));
  const services::FileEntry first = chosen.front();
  if (chosen.size() == 1 && app_.commands().canOpen(first)) {
    menu.add(Action::Open, [this, first] {
      endSelection();
      openEntry(first);
    });
    menu.add(Action::OpenWith, app_.commands().openWithItems(first));
  }
  menu.add(Action::Restore, [this, uris] {
    endSelection();
    app_.commands().restore(uris);
  });
  menu.add(Action::Cut, [this, uris] {
    endSelection();
    cutOrCopy(true, uris);
  });
  menu.add(Action::Copy, [this, uris] {
    endSelection();
    cutOrCopy(false, uris);
  });
  menu.add(Action::Paste, [this, first] {
    endSelection();
    paste(first.uri);
  });
  menu.add(Action::Rename, [this, first] { rename(first); });
  menu.add(Action::Duplicate, [this, uris] {
    endSelection();
    app_.commands().duplicate(uris);
  });
  menu.add(Action::CopyTo, [this, uris] {
    endSelection();
    app_.pick(services::OperationType::Copy, uris);
  });
  menu.add(Action::MoveTo, [this, uris] {
    endSelection();
    app_.pick(services::OperationType::Move, uris);
  });
  menu.separator();
  menu.add(Action::Trash, [this, chosen] {
    endSelection();
    trash(chosen, false);
  });
  menu.add(Action::Delete, [this, chosen] {
    endSelection();
    trash(chosen, true);
  });
  menu.separator();
  menu.add(Action::Properties, [this, first] {
    endSelection();
    app_.showProperties(first.uri);
  });
  show(menu.take(), placement, std::move(anchor), point, "selection");
}

std::vector<toolkit::MenuItem> FolderScreen::sortItems() {
  const ViewChoice view = app_.view();
  std::vector<toolkit::MenuItem> items;
  const char* const names[] = {"Name", "Size", "Date modified", "Type"};
  for (int i = 0; i < 4; ++i) {
    items.push_back({.kind = toolkit::MenuItem::Kind::Radio,
                     .label = names[i],
                     .activate =
                         [this, i] {
                           ViewChoice next = app_.view();
                           next.sort = static_cast<services::SortKey>(i);
                           app_.setView(next);
                         },
                     .checked = static_cast<int>(view.sort) == i});
  }
  items.push_back(toolkit::menuSeparator());
  items.push_back({.kind = toolkit::MenuItem::Kind::Check,
                   .label = "Reverse order",
                   .activate =
                       [this] {
                         ViewChoice next = app_.view();
                         next.ascending = !next.ascending;
                         app_.setView(next);
                       },
                   .checked = !view.ascending});
  return items;
}

toolkit::MenuItem FolderScreen::previewsItem() {
  return {.kind = toolkit::MenuItem::Kind::Check,
          .label = "Show previews",
          .activate =
              [this] {
                ViewChoice next = app_.view();
                next.previews = !next.previews;
                app_.setView(next);
              },
          .checked = app_.view().previews};
}

// What the place offers, at its empty space.
void FolderScreen::placeMenu(std::optional<SkPoint> point) {
  using Action = services::FileAction;
  interface::FileMenu menu(context({}));
  menu.add(Action::Paste, [this] { paste(uri_); });
  menu.add(Action::NewFolder, [this] { create(true); });
  menu.add(Action::NewFile, [this] { create(false); });
  menu.add(Action::EmptyTrash, [this] { app_.commands().emptyTrash(); });
  menu.separator();
  if (!selecting_) {
    menu.add(Action::Select, [this] { beginSelection({}); });
  }
  menu.add(Action::SelectAll, [this] { selectAll(); });
  if (kind_ == services::Folder::Kind::Directory && !app_.picking()) {
    menu.separator();
    menu.item({.label = "Sort by", .icon = "action/sort-asc", .submenu = sortItems()});
    menu.separator();
    menu.add(Action::Properties, [this] { app_.showProperties(uri_); });
  }
  const SkRect at = scroll_->boundsInSurface();
  show(
      menu.take(), toolkit::MenuPlacement::Context, [at] { return std::optional(at); }, point,
      "place");
}

// What the header's button offers, of the whole screen.
void FolderScreen::overflowMenu() {
  using Action = services::FileAction;
  interface::FileMenu menu(context({}));
  if (!selecting_) {
    menu.add(Action::Select, [this] { beginSelection({}); });
  }
  menu.add(Action::SelectAll, [this] { selectAll(); });
  menu.separator();
  if (!app_.picking()) {
    if (kind_ == services::Folder::Kind::Directory) {
      menu.item({.label = "Sort by", .icon = "action/sort-asc", .submenu = sortItems()});
    }
    menu.item(previewsItem());
  }
  menu.separator();
  menu.add(Action::Paste, [this] { paste(uri_); });
  menu.add(Action::NewFolder, [this] { create(true); });
  menu.add(Action::NewFile, [this] { create(false); });
  menu.add(Action::EmptyTrash, [this] { app_.commands().emptyTrash(); });
  menu.separator();
  if (kind_ == services::Folder::Kind::Directory && !app_.picking()) {
    menu.add(Action::Properties, [this] { app_.showProperties(uri_); });
  }
  show(
      menu.take(), toolkit::MenuPlacement::Overflow,
      [this]() -> std::optional<SkRect> {
        return more_ ? std::optional(more_->boundsInSurface()) : std::nullopt;
      },
      std::nullopt, "overflow");
}

void FolderScreen::startSearch() {
  searching_ = true;
  results_.clear();
  found_ = false;
  search_->setVisible(true);
  search_->clear();
  search_->focus();
  refresh();
}

void FolderScreen::endSearch() {
  searching_ = false;
  searchDelay_.reset();
  ++searchGeneration_;
  results_.clear();
  search_->clear();
  search_->setVisible(false);
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  refresh();
}

void FolderScreen::search(const std::string& text) {
  searchDelay_.reset();
  const std::uint64_t generation = ++searchGeneration_;
  if (text.empty()) {
    results_.clear();
    refresh();
    return;
  }
  services::runInThread<std::vector<services::FileEntry>>(
      cancellable_.get(),
      [folder = uri_, text, hidden = app_.showHidden()] {
        return searchBelow(folder, text, hidden);
      },
      [this, generation](std::vector<services::FileEntry>& found) {
        if (generation == searchGeneration_) {
          results_ = std::move(found);
          found_ = true;
          refresh();
        }
      });
}

bool FolderScreen::handleShortcut(const toolkit::KeyEvent& event) {
  using Action = services::FileAction;
  const std::vector<services::FileEntry> chosen = selectedEntries();
  const auto can = [this, &chosen](Action action) {
    return services::applies(action, context(chosen));
  };
  if (event.control && !event.alt) {
    switch (event.keysym) {
      case XKB_KEY_a:
      case XKB_KEY_A:
        if (services::applies(Action::SelectAll, context({}))) {
          selectAll();
        }
        return true;
      case XKB_KEY_c:
      case XKB_KEY_C:
        if (can(Action::Copy)) {
          cutOrCopy(false, selectedUris());
        }
        return true;
      case XKB_KEY_x:
      case XKB_KEY_X:
        if (can(Action::Cut)) {
          cutOrCopy(true, selectedUris());
        }
        return true;
      case XKB_KEY_v:
      case XKB_KEY_V:
        if (services::applies(Action::Paste, context({}))) {
          paste(uri_);
        }
        return true;
      case XKB_KEY_f:
      case XKB_KEY_F:
        if (kind_ == services::Folder::Kind::Directory && !app_.picking()) {
          startSearch();
        }
        return true;
      default:
        return false;
    }
  }
  if (event.keysym == XKB_KEY_Menu || (event.keysym == XKB_KEY_F10 && event.shift)) {
    if (chosen.empty()) {
      placeMenu(std::nullopt);
    } else {
      selectionMenu(
          std::nullopt, [this, uri = chosen.front().uri] { return list_->itemRect(uri); },
          toolkit::MenuPlacement::Context);
    }
    return true;
  }
  if (event.keysym == XKB_KEY_F2 && can(Action::Rename)) {
    rename(chosen.front());
    return true;
  }
  if (event.keysym == XKB_KEY_Delete && !chosen.empty()) {
    const bool permanently =
        kind_ == services::Folder::Kind::Trash || event.shift || !can(Action::Trash);
    if (can(permanently ? Action::Delete : Action::Trash)) {
      endSelection();
      trash(chosen, permanently);
    }
    return true;
  }
  return false;
}

}  // namespace veyrune::files
