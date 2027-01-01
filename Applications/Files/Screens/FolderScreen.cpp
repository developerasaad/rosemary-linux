// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Screens/FolderScreen.h"

#include <glib.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <utility>

#include "Applications/Files/Components/FileList.h"
#include "Applications/Files/Components/ToolButton.h"
#include "Applications/Files/Files.h"
#include "Foundation/Handle.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Skeleton.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Storage/Paths.h"

namespace veyrune::files {
namespace {

constexpr float kHeaderHeight = 56;
constexpr auto kSearchDelay = std::chrono::milliseconds(300);
constexpr std::size_t kMostResults = 500;
constexpr std::size_t kMostSearched = 50000;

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
  scroll_ = &column_->emplace<toolkit::ScrollView>();
  scroll_->setFlex(1);
  auto& content = scroll_->setContent(std::make_unique<toolkit::Linear>(
      toolkit::Axis::Vertical, 0.0F, toolkit::Insets{0, 0, 0, 24}));
  message_ = &content.emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F,
                                               toolkit::Insets::symmetric(24, 24));
  list_ = &content.emplace<FileList>(
      app_.environment().images, app_.thumbnails(),
      FileList::Callbacks{.tap = [this](std::size_t index) { tap(index); },
                          .hold = [this](std::size_t index) { hold(index); }});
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
  });
  showCrumbs();
  refresh();
}

FolderScreen::~FolderScreen() { app_.thumbnails().forget(this); }

void FolderScreen::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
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

void FolderScreen::update() {
  // A new screen below may have replaced the callback.
  app_.thumbnails().setOnReady(this, [this] { list_->invalidate(); });
  refresh();
}

void FolderScreen::refresh() {
  std::vector<services::FileEntry> entries;
  const std::optional<services::FolderContents>& contents = folder_->contents();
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
  std::erase_if(selected_, [&entries](const std::string& uri) {
    return std::none_of(entries.begin(), entries.end(),
                        [&uri](const services::FileEntry& entry) { return entry.uri == uri; });
  });
  if (selecting_ && selected_.empty()) {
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
  showHeader();
  showBottom();
  requestLayout();
}

void FolderScreen::showHeader() {
  const std::string key = std::string(selecting_ ? "s" : "b") + std::to_string(selected_.size()) +
                          (app_.view().grid ? "g" : "l") + (app_.picking() ? "p" : "") +
                          (searching_ ? "f" : "");
  if (key == shownHeader_) {
    return;
  }
  shownHeader_ = key;
  header_->clearChildren();
  if (selecting_) {
    auto& close = header_->emplace<toolkit::GlyphButton>(toolkit::Glyph::Close, "Clear selection");
    close.setOnClick([this] { endSelection(); });
  } else {
    auto& previous = header_->emplace<toolkit::GlyphButton>(toolkit::Glyph::Back, "Back");
    previous.setOnClick([this] {
      if (!this->back()) {
        app_.pop();
      }
    });
  }
  auto& label = header_->emplace<toolkit::Label>(
      selecting_ ? std::to_string(selected_.size()) + " selected" : title(),
      toolkit::TextRole::Headline);
  label.setFlex(1);
  label.setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  interface::Images& images = app_.environment().images;
  const bool directory = kind_ == services::Folder::Kind::Directory;
  if (selecting_) {
    auto& all = header_->emplace<ToolButton>(images, "action/select-all", "Select all");
    all.setOnClick([this] { selectAll(); });
    return;
  }
  if (directory && !app_.picking()) {
    auto& find = header_->emplace<ToolButton>(images, "action/search", "Search");
    find.setOnClick([this] {
      if (searching_) {
        endSearch();
      } else {
        startSearch();
      }
    });
  }
  auto& view = header_->emplace<ToolButton>(
      images, app_.view().grid ? "action/view-list" : "action/view-grid",
      app_.view().grid ? "Show as list" : "Show as grid");
  view.setOnClick([this] {
    ViewChoice next = app_.view();
    next.grid = !next.grid;
    app_.setView(next);
  });
  if (kind_ != services::Folder::Kind::Recent) {
    auto& more = header_->emplace<ToolButton>(images, "action/more", "More");
    more.setOnClick([this] { folderMenu(); });
  }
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
  }
}

void FolderScreen::showBottom() {
  std::string key;
  if (app_.picking()) {
    key = std::string("p") + (writable() ? "w" : "");
  } else if (selecting_) {
    const std::vector<services::FileEntry> chosen = selectedEntries();
    const bool trashable =
        std::all_of(chosen.begin(), chosen.end(), [](const auto& each) { return each.canTrash; });
    key = std::string("s") + (trashable ? "t" : "");
  } else if (writable() && app_.clipboard()) {
    key = "v" + std::to_string(app_.clipboard()->uris.size());
  } else if (kind_ == services::Folder::Kind::Trash && folder_->contents() &&
             !folder_->contents()->entries.empty()) {
    key = "e";
  }
  if (key == shownBottom_) {
    return;
  }
  shownBottom_ = key;
  bottom_->clearChildren();
  bottom_->setVisible(!key.empty());
  const auto action = [this](const std::string& name, toolkit::ButtonStyle style,
                             std::function<void()> act) -> toolkit::Button& {
    auto& button = bottom_->emplace<toolkit::Button>(name, style);
    button.setFlex(1);
    button.setOnClick(std::move(act));
    return button;
  };
  if (key.starts_with("p")) {
    action("Cancel", toolkit::ButtonStyle::Tonal, [this] { app_.cancelPick(); });
    const bool move = app_.picking()->type == services::OperationType::Move;
    action(move ? "Move here" : "Copy here", toolkit::ButtonStyle::Filled, [this] {
      app_.confirmPick(uri_);
    }).setEnabled(writable());
  } else if (key.starts_with("s")) {
    if (kind_ == services::Folder::Kind::Trash) {
      action("Restore", toolkit::ButtonStyle::Tonal, [this] {
        const std::vector<std::string> chosen = selectedUris();
        endSelection();
        app_.commands().restore(chosen);
      });
      action("Delete", toolkit::ButtonStyle::Tonal, [this] { trashSelected(true); });
    } else {
      action("Copy", toolkit::ButtonStyle::Tonal, [this] {
        app_.putOnClipboard(false, selectedUris());
        endSelection();
      });
      action("Cut", toolkit::ButtonStyle::Tonal, [this] {
        app_.putOnClipboard(true, selectedUris());
        endSelection();
      });
      const bool trashable = key.size() > 1;
      action(trashable ? "Trash" : "Delete", toolkit::ButtonStyle::Tonal,
             [this, trashable] { trashSelected(!trashable); });
      action("More", toolkit::ButtonStyle::Tonal, [this] { selectionMenu(); });
    }
  } else if (key.starts_with("v")) {
    const std::size_t count = app_.clipboard()->uris.size();
    action(count == 1 ? std::string("Paste 1 item") : "Paste " + std::to_string(count) + " items",
           toolkit::ButtonStyle::Filled, [this] { paste(); });
  } else if (key == "e") {
    action("Empty Trash", toolkit::ButtonStyle::Tonal, [this] { app_.commands().emptyTrash(); });
  }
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

void FolderScreen::tap(std::size_t index) {
  if (index >= list_->entries().size()) {
    return;
  }
  const services::FileEntry entry = list_->entries()[index];
  if (selecting_) {
    if (!selected_.erase(entry.uri)) {
      selected_.insert(entry.uri);
    }
    if (selected_.empty()) {
      selecting_ = false;
    }
    refresh();
    return;
  }
  if (kind_ == services::Folder::Kind::Trash) {
    trashedMenu(entry);
    return;
  }
  if (entry.folder) {
    app_.showFolder(entry.uri);
    return;
  }
  app_.commands().open(entry);
}

void FolderScreen::hold(std::size_t index) {
  if (app_.picking() || index >= list_->entries().size()) {
    return;
  }
  if (selecting_) {
    tap(index);
    return;
  }
  selecting_ = true;
  selected_ = {list_->entries()[index].uri};
  refresh();
}

void FolderScreen::endSelection() {
  selecting_ = false;
  selected_.clear();
  refresh();
}

void FolderScreen::selectAll() {
  selected_.clear();
  for (const services::FileEntry& entry : list_->entries()) {
    selected_.insert(entry.uri);
  }
  selecting_ = !selected_.empty();
  refresh();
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

void FolderScreen::folderMenu() {
  enum class Choice { Sort, NewFolder, NewFile, Paste, Select, Properties, Empty };
  std::vector<std::pair<std::string, Choice>> choices;
  if (kind_ == services::Folder::Kind::Directory) {
    choices.emplace_back("Sort by", Choice::Sort);
    if (writable()) {
      choices.emplace_back("New folder", Choice::NewFolder);
      choices.emplace_back("New file", Choice::NewFile);
      if (app_.clipboard()) {
        choices.emplace_back("Paste", Choice::Paste);
      }
    }
    choices.emplace_back("Select all", Choice::Select);
    choices.emplace_back("Properties", Choice::Properties);
  } else {
    choices.emplace_back("Select all", Choice::Select);
    choices.emplace_back("Empty Trash", Choice::Empty);
  }
  std::vector<std::string> labels;
  for (const auto& [label, choice] : choices) {
    labels.push_back(label);
  }
  app_.environment().dialogs.show({.choices = labels,
                                   .accept = {},
                                   .accepted =
                                       [this, choices](const std::vector<std::string>& values) {
                                         const std::size_t index = std::stoul(values.at(0));
                                         if (index >= choices.size()) {
                                           return;
                                         }
                                         switch (choices[index].second) {
                                           case Choice::Sort:
                                             sortMenu();
                                             break;
                                           case Choice::NewFolder:
                                             app_.commands().create(uri_, true);
                                             break;
                                           case Choice::NewFile:
                                             app_.commands().create(uri_, false);
                                             break;
                                           case Choice::Paste:
                                             paste();
                                             break;
                                           case Choice::Select:
                                             selectAll();
                                             break;
                                           case Choice::Properties:
                                             app_.showProperties(uri_);
                                             break;
                                           case Choice::Empty:
                                             app_.commands().emptyTrash();
                                             break;
                                         }
                                       },
                                   .owner = std::weak_ptr<const void>(alive_),
                                   .dismissible = true});
}

void FolderScreen::sortMenu() {
  const ViewChoice view = app_.view();
  app_.environment().dialogs.show(
      {.title = "Sort by",
       .choices = {"Name", "Size", "Date modified", "Type",
                   view.ascending ? "Reverse the order" : "Normal order"},
       .selected = static_cast<std::size_t>(view.sort),
       .accept = {},
       .accepted =
           [this](const std::vector<std::string>& values) {
             const std::size_t index = std::stoul(values.at(0));
             ViewChoice next = app_.view();
             if (index < 4) {
               next.sort = static_cast<services::SortKey>(index);
             } else {
               next.ascending = !next.ascending;
             }
             app_.setView(next);
           },
       .owner = std::weak_ptr<const void>(alive_),
       .dismissible = true});
}

void FolderScreen::selectionMenu() {
  enum class Choice { Open, OpenWith, Rename, Duplicate, CopyTo, MoveTo, Properties, Delete };
  const std::vector<services::FileEntry> chosen = selectedEntries();
  if (chosen.empty()) {
    return;
  }
  const bool one = chosen.size() == 1;
  const bool removable =
      std::all_of(chosen.begin(), chosen.end(), [](const auto& each) { return each.canDelete; });
  std::vector<std::pair<std::string, Choice>> choices;
  if (one) {
    choices.emplace_back("Open", Choice::Open);
    if (!chosen.front().folder) {
      choices.emplace_back("Open with", Choice::OpenWith);
    }
    if (chosen.front().canRename) {
      choices.emplace_back("Rename", Choice::Rename);
    }
  }
  if (kind_ == services::Folder::Kind::Directory) {
    choices.emplace_back("Duplicate", Choice::Duplicate);
  }
  choices.emplace_back("Copy to", Choice::CopyTo);
  if (removable) {
    choices.emplace_back("Move to", Choice::MoveTo);
    choices.emplace_back("Delete permanently", Choice::Delete);
  }
  if (one) {
    choices.emplace_back("Properties", Choice::Properties);
  }
  std::vector<std::string> labels;
  for (const auto& [label, choice] : choices) {
    labels.push_back(label);
  }
  app_.environment().dialogs.show(
      {.title = interface::describeSelection(chosen),
       .choices = labels,
       .accept = {},
       .accepted =
           [this, choices, chosen](const std::vector<std::string>& values) {
             const std::size_t index = std::stoul(values.at(0));
             if (index >= choices.size()) {
               return;
             }
             std::vector<std::string> uris;
             for (const services::FileEntry& entry : chosen) {
               uris.push_back(entry.uri);
             }
             const Choice choice = choices[index].second;
             if (choice == Choice::Delete) {
               app_.commands().remove(uris, interface::describeSelection(chosen));
               endSelection();
               return;
             }
             endSelection();
             switch (choice) {
               case Choice::Open:
                 if (chosen.front().folder) {
                   app_.showFolder(chosen.front().uri);
                 } else {
                   app_.commands().open(chosen.front());
                 }
                 break;
               case Choice::OpenWith:
                 app_.commands().openWith(chosen.front());
                 break;
               case Choice::Rename:
                 app_.commands().rename(chosen.front());
                 break;
               case Choice::Duplicate:
                 app_.commands().duplicate(uris);
                 break;
               case Choice::CopyTo:
                 app_.pick(services::OperationType::Copy, uris);
                 break;
               case Choice::MoveTo:
                 app_.pick(services::OperationType::Move, uris);
                 break;
               case Choice::Properties:
                 app_.showProperties(chosen.front().uri);
                 break;
               case Choice::Delete:
                 break;
             }
           },
       .owner = std::weak_ptr<const void>(alive_),
       .dismissible = true});
}

void FolderScreen::trashedMenu(const services::FileEntry& entry) {
  app_.environment().dialogs.show({.title = entry.name,
                                   .choices = {"Restore", "Delete permanently", "Properties"},
                                   .accept = {},
                                   .accepted =
                                       [this, entry](const std::vector<std::string>& values) {
                                         const std::size_t index = std::stoul(values.at(0));
                                         if (index == 0) {
                                           app_.commands().restore({entry.uri});
                                         } else if (index == 1) {
                                           app_.commands().remove({entry.uri},
                                                                  "\u201C" + entry.name + "\u201D");
                                         } else {
                                           app_.showProperties(entry.uri);
                                         }
                                       },
                                   .owner = std::weak_ptr<const void>(alive_),
                                   .dismissible = true});
}

void FolderScreen::trashSelected(bool permanently) {
  const std::vector<services::FileEntry> chosen = selectedEntries();
  std::vector<std::string> uris;
  for (const services::FileEntry& entry : chosen) {
    uris.push_back(entry.uri);
  }
  if (uris.empty()) {
    return;
  }
  endSelection();
  if (permanently) {
    app_.commands().remove(uris, interface::describeSelection(chosen));
  } else {
    app_.commands().trash(uris);
  }
}

void FolderScreen::paste() {
  if (writable() && app_.clipboard()) {
    app_.commands().paste(*app_.clipboard(), uri_);
  }
}

bool FolderScreen::contextRequested(SkPoint) {
  if (app_.picking() || selecting_) {
    return false;
  }
  folderMenu();
  return true;
}

bool FolderScreen::handleShortcut(const toolkit::KeyEvent& event) {
  const bool trash = kind_ == services::Folder::Kind::Trash;
  if (event.control && !event.alt) {
    switch (event.keysym) {
      case XKB_KEY_a:
      case XKB_KEY_A:
        selectAll();
        return true;
      case XKB_KEY_c:
      case XKB_KEY_C:
      case XKB_KEY_x:
      case XKB_KEY_X:
        if (!trash && !selected_.empty()) {
          app_.putOnClipboard(event.keysym == XKB_KEY_x || event.keysym == XKB_KEY_X,
                              selectedUris());
        }
        return true;
      case XKB_KEY_v:
      case XKB_KEY_V:
        paste();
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
  if (event.keysym == XKB_KEY_F2 && selected_.size() == 1 && !trash) {
    const std::vector<services::FileEntry> chosen = selectedEntries();
    endSelection();
    if (!chosen.empty()) {
      app_.commands().rename(chosen.front());
    }
    return true;
  }
  if (event.keysym == XKB_KEY_Delete && !selected_.empty()) {
    trashSelected(trash || event.shift);
    return true;
  }
  return false;
}

}  // namespace veyrune::files
