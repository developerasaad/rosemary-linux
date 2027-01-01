// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Screens/Home/Home.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <memory>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Places.h"
#include "include/core/SkCanvas.h"

namespace veyrune::interface {
namespace {

constexpr float kPadding = 12;
constexpr float kBarHeight = 56;
constexpr auto kLongPress = std::chrono::milliseconds(450);
constexpr float kSlop = 12;
constexpr float kPendingCut = 0.45F;
constexpr float kSelectionAlpha = 0.25F;
constexpr float kSelectionRadius = 16;

std::unique_ptr<toolkit::Grid> screenGrid() {
  return std::make_unique<toolkit::Grid>(Home::kColumns, Home::kRowHeight, 0.0F,
                                         toolkit::Insets::all(kPadding));
}

}  // namespace

// A file on home: a tile that also shows that it is selected.
class Home::FileTile final : public toolkit::Button {
 public:
  explicit FileTile(std::string title)
      : toolkit::Button(std::move(title), toolkit::ButtonStyle::Tile) {}
  void setSelected(bool selected) {
    if (selected != selected_) {
      selected_ = selected;
      invalidate();
    }
  }
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override {
    if (selected_) {
      toolkit::fillRect(
          canvas, localBounds().makeInset(2, 2), kSelectionRadius,
          toolkit::withAlpha(appearance.color(toolkit::ColorRole::Accent), kSelectionAlpha));
    }
    toolkit::Button::paint(canvas, appearance);
  }

 private:
  bool selected_ = false;
};

Home::Home(Context& context, float topInset, float bottomInset,
           std::function<void(const std::string&)> open, Files files)
    : context_(context),
      topInset_(topInset),
      bottomInset_(bottomInset),
      open_(std::move(open)),
      files_(std::move(files)) {
  carousel_ = &emplace<toolkit::Carousel>();
  dots_ = &emplace<toolkit::ScreenIndicator>();
  bar_ = &emplace<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 24.0F,
                                  toolkit::Insets::symmetric(12, 6));
  auto& row = bar_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 4.0F);
  count_ = &row.emplace<toolkit::Label>("", toolkit::TextRole::Label);
  count_->setFlex(1);
  count_->setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  const auto action = [&row](const char* title, std::function<void()> act) {
    auto& button = row.emplace<toolkit::Button>(title, toolkit::ButtonStyle::Plain);
    button.setOnClick(std::move(act));
  };
  action("Cut", [this] {
    files_.setClipboard({.cut = true, .uris = selected()});
    back();
  });
  action("Copy", [this] {
    files_.setClipboard({.cut = false, .uris = selected()});
    back();
  });
  action("Trash", [this] {
    const std::vector<std::string> chosen = selected();
    back();
    files_.commands->trash(chosen);
  });
  action("Done", [this] { back(); });
  bar_->setVisible(false);
  // The swipe takes the touch, whose release then never comes here.
  carousel_->setOnDragStart([this] {
    press_.reset();
    pressTimer_.reset();
  });
  carousel_->setOnScreenChanged([this](int shown) {
    dots_->setScreens(shown, carousel_->screenCount());
    changed();
  });
  subscription_ = context_.applications.changed().connect([this] { refresh(); });
  if (const std::optional<std::string> path = services::homeScreenFolder()) {
    folder_ = std::make_unique<services::Folder>(context_.loop, services::Folder::Kind::Directory,
                                                 services::uriFromPath(*path));
    folderChanged_ = folder_->changed().connect([this] { readFiles(); });
    preferencesChanged_ = context_.preferences.changed().connect([this] { readFiles(); });
  }
  refresh();
}

void Home::refresh() {
  std::vector<Entry> entries;
  if (const auto& installed = context_.applications.entries()) {
    for (const services::ApplicationEntry& entry : *installed) {
      entries.push_back({entry.id, entry.name, entry.iconName, entry.startupClass});
    }
  }
  if (entries != entries_) {
    entries_ = std::move(entries);
  }
  outdated_ = true;
  requestLayout();
}

void Home::readFiles() {
  std::vector<services::FileEntry> files;
  if (folder_ && folder_->contents()) {
    files = services::arranged(folder_->contents()->entries,
                               {.key = services::SortKey::Name,
                                .ascending = true,
                                .showHidden = context_.preferences.state().showHidden});
  }
  if (files == fileEntries_) {
    return;
  }
  fileEntries_ = std::move(files);
  // A file that is gone is not selected any more.
  std::erase_if(chosen_, [this](const std::string& uri) { return !file(uri); });
  if (selecting_ && chosen_.empty()) {
    selecting_ = false;
  }
  outdated_ = true;
  requestLayout();
}

std::vector<Home::Tile> Home::tiles() const {
  std::vector<Tile> found;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    const Entry& entry = entries_[i];
    Tile tile{
        .id = entry.id, .name = entry.name, .startupClass = entry.startupClass, .icon = nullptr};
    if (const auto image = images_.find(entry.id); image != images_.end()) {
      tile.icon = image->second;
    }
    const auto button = tiles_.find(entry.id);
    if (button != tiles_.end() && capacity_ > 0 &&
        static_cast<int>(i) / capacity_ == carousel_->screen()) {
      const SkPoint origin = button->second->originInSurface();
      tile.area = button->second->iconArea(appearance()).makeOffset(origin.x(), origin.y()).round();
    }
    found.push_back(std::move(tile));
  }
  return found;
}

void Home::setIconHidden(const std::string& name, bool hidden) {
  if (hidden) {
    hidden_.insert(name);
  } else {
    hidden_.erase(name);
  }
  for (const Entry& entry : entries_) {
    if (const auto found = tiles_.find(entry.id); found != tiles_.end()) {
      found->second->setIconShown(!this->hidden(entry));
    }
  }
}

bool Home::hidden(const Entry& entry) const {
  const std::string_view id(entry.id);
  const std::string name(id.ends_with(".desktop") ? id.substr(0, id.size() - 8) : id);
  return hidden_.contains(name) || hidden_.contains(entry.startupClass);
}

void Home::changed() {
  if (tilesChanged_) {
    tilesChanged_();
  }
}

void Home::layoutChildren(const toolkit::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height() - bottomInset_;
  const SkRect area = SkRect::MakeLTRB(0, topInset_ + 8, width, std::max(height - 32, topInset_));
  carousel_->arrange(area, appearance);
  const SkSize dots = dots_->measure({width, 16}, appearance);
  dots_->arrange(SkRect::MakeXYWH((width - dots.width()) / 2, height - 24, dots.width(), 16),
                 appearance);
  bar_->measure({width - 2 * kPadding, kBarHeight}, appearance);
  bar_->arrange(
      SkRect::MakeXYWH(kPadding, height - kBarHeight - 4, width - 2 * kPadding, kBarHeight),
      appearance);
  // How many tiles fit depends on the height that the grid got.
  const int capacity = std::max(screenGrid()->capacity(carousel_->size()), kColumns);
  if (capacity != capacity_ || outdated_) {
    capacity_ = capacity;
    outdated_ = false;
    rebuild();
    carousel_->arrange(area, appearance);
    changed();
  }
}

void Home::rebuild() {
  tiles_.clear();
  fileTiles_.clear();
  icons_.clear();
  carousel_->clearChildren();
  toolkit::Grid* grid = nullptr;
  const auto cell = [this, &grid](std::size_t index) -> toolkit::Grid& {
    if (index % static_cast<std::size_t>(capacity_) == 0) {
      grid = &carousel_->addScreen(screenGrid());
    }
    return *grid;
  };
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    const Entry& entry = entries_[i];
    toolkit::Button& button =
        cell(i).emplace<toolkit::Button>(entry.name, toolkit::ButtonStyle::Tile);
    button.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    button.setOnClick([this, id = entry.id] {
      const auto open = open_;
      open(id);
    });
    // Its last image until the one asked for arrives, so that nothing blinks.
    if (const auto known = images_.find(entry.id); known != images_.end()) {
      button.setIcon(known->second);
    }
    button.setIconShown(!hidden(entry));
    tiles_[entry.id] = &button;
    context_.images.application(icons_[entry.id], entry.icon, appearance().metrics.iconApplication,
                                appearance().dark, [this, id = entry.id](sk_sp<SkImage> image) {
                                  if (const auto found = tiles_.find(id); found != tiles_.end()) {
                                    images_[id] = image;
                                    found->second->setIcon(std::move(image));
                                    changed();
                                  }
                                });
  }
  for (std::size_t i = 0; i < fileEntries_.size(); ++i) {
    const services::FileEntry& entry = fileEntries_[i];
    FileTile& tile = cell(entries_.size() + i).emplace<FileTile>(entry.name);
    tile.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    tile.setOnClick([this, uri = entry.uri] { tapFile(uri); });
    tile.setOnLongPress([this, uri = entry.uri] { fileMenu(uri); });
    if (const auto known = images_.find(entry.uri); known != images_.end()) {
      tile.setIcon(known->second);
    }
    fileTiles_[entry.uri] = &tile;
    context_.images.file(icons_[entry.uri], entry.icons, appearance().metrics.iconApplication,
                         appearance().dark, [this, uri = entry.uri](sk_sp<SkImage> image) {
                           if (const auto found = fileTiles_.find(uri); found != fileTiles_.end()) {
                             images_[uri] = image;
                             found->second->setIcon(std::move(image));
                           }
                         });
  }
  markFiles();
  showSelection();
  carousel_->setScreen(std::min(carousel_->screen(), std::max(carousel_->screenCount() - 1, 0)),
                       false);
  dots_->setScreens(carousel_->screen(), carousel_->screenCount());
}

const services::FileEntry* Home::file(const std::string& uri) const {
  const auto found =
      std::find_if(fileEntries_.begin(), fileEntries_.end(),
                   [&uri](const services::FileEntry& each) { return each.uri == uri; });
  return found == fileEntries_.end() ? nullptr : &*found;
}

std::vector<std::string> Home::selected() const { return {chosen_.begin(), chosen_.end()}; }

void Home::markFiles() {
  const std::optional<foundation::FileSelection>* clipboard =
      files_.clipboard ? &files_.clipboard() : nullptr;
  for (const auto& [uri, tile] : fileTiles_) {
    tile->setSelected(chosen_.contains(uri));
    const bool cut = clipboard && *clipboard && (*clipboard)->cut &&
                     std::find((*clipboard)->uris.begin(), (*clipboard)->uris.end(), uri) !=
                         (*clipboard)->uris.end();
    tile->setOpacity(cut ? kPendingCut : 1.0F);
  }
}

void Home::showSelection() {
  bar_->setVisible(selecting_);
  dots_->setVisible(!selecting_);
  count_->setText(std::to_string(chosen_.size()) + " selected");
}

void Home::clipboardChanged() { markFiles(); }

bool Home::back() {
  if (!selecting_) {
    return false;
  }
  selecting_ = false;
  chosen_.clear();
  markFiles();
  showSelection();
  requestLayout();
  return true;
}

void Home::tapFile(const std::string& uri) {
  if (selecting_) {
    if (!chosen_.erase(uri)) {
      chosen_.insert(uri);
    }
    if (chosen_.empty()) {
      back();
      return;
    }
    markFiles();
    showSelection();
    return;
  }
  if (const services::FileEntry* entry = file(uri)) {
    files_.commands->open(*entry);
  }
}

void Home::fileMenu(const std::string& uri) {
  const services::FileEntry* entry = file(uri);
  if (!entry || !files_.commands) {
    return;
  }
  if (selecting_) {
    tapFile(uri);
    return;
  }
  enum class Choice { Open, OpenWith, Select, Cut, Copy, Rename, Duplicate, Trash, Show };
  std::vector<std::pair<std::string, Choice>> choices = {{"Open", Choice::Open}};
  if (!entry->folder) {
    choices.emplace_back("Open with", Choice::OpenWith);
  }
  choices.emplace_back("Select", Choice::Select);
  choices.emplace_back("Cut", Choice::Cut);
  choices.emplace_back("Copy", Choice::Copy);
  if (entry->canRename) {
    choices.emplace_back("Rename", Choice::Rename);
  }
  choices.emplace_back("Duplicate", Choice::Duplicate);
  choices.emplace_back("Move to Trash", Choice::Trash);
  choices.emplace_back("Show in Files", Choice::Show);
  std::vector<std::string> labels;
  for (const auto& [label, choice] : choices) {
    labels.push_back(label);
  }
  context_.dialogs.show(
      {.title = entry->name,
       .choices = labels,
       .accept = {},
       .accepted =
           [this, choices, entry = *entry](const std::vector<std::string>& values) {
             const std::size_t index = std::stoul(values.at(0));
             if (index >= choices.size()) {
               return;
             }
             switch (choices[index].second) {
               case Choice::Open:
                 files_.commands->open(entry);
                 break;
               case Choice::OpenWith:
                 files_.commands->openWith(entry);
                 break;
               case Choice::Select:
                 selecting_ = true;
                 chosen_ = {entry.uri};
                 markFiles();
                 showSelection();
                 requestLayout();
                 break;
               case Choice::Cut:
                 files_.setClipboard({.cut = true, .uris = {entry.uri}});
                 break;
               case Choice::Copy:
                 files_.setClipboard({.cut = false, .uris = {entry.uri}});
                 break;
               case Choice::Rename:
                 files_.commands->rename(entry);
                 break;
               case Choice::Duplicate:
                 files_.commands->duplicate({entry.uri});
                 break;
               case Choice::Trash:
                 files_.commands->trash({entry.uri});
                 break;
               case Choice::Show:
                 if (folder_) {
                   files_.commands->open({.uri = folder_->uri(),
                                          .name = {},
                                          .mime = {},
                                          .icons = {},
                                          .folder = true});
                 }
                 break;
             }
           },
       .owner = std::weak_ptr<const void>(alive_),
       .dismissible = true});
}

void Home::emptyMenu() {
  if (!folder_ || !files_.commands) {
    return;
  }
  enum class Choice { Paste, Folder, File, Show };
  std::vector<std::pair<std::string, Choice>> choices;
  if (files_.clipboard && files_.clipboard()) {
    choices.emplace_back("Paste", Choice::Paste);
  }
  choices.emplace_back("New folder", Choice::Folder);
  choices.emplace_back("New file", Choice::File);
  choices.emplace_back("Open in Files", Choice::Show);
  std::vector<std::string> labels;
  for (const auto& [label, choice] : choices) {
    labels.push_back(label);
  }
  context_.dialogs.show(
      {.title = "Home screen",
       .choices = labels,
       .accept = {},
       .accepted =
           [this, choices](const std::vector<std::string>& values) {
             const std::size_t index = std::stoul(values.at(0));
             if (index >= choices.size()) {
               return;
             }
             const std::string folder = folder_->uri();
             switch (choices[index].second) {
               case Choice::Paste:
                 if (const auto& clipboard = files_.clipboard()) {
                   files_.commands->paste(*clipboard, folder);
                 }
                 break;
               case Choice::Folder:
                 files_.commands->create(folder, true);
                 break;
               case Choice::File:
                 files_.commands->create(folder, false);
                 break;
               case Choice::Show:
                 files_.commands->open(
                     {.uri = folder, .name = {}, .mime = {}, .icons = {}, .folder = true});
                 break;
             }
           },
       .owner = std::weak_ptr<const void>(alive_),
       .dismissible = true});
}

bool Home::onTile(SkPoint local) const {
  const SkPoint at = local + originInSurface();
  const auto contains = [&at](const toolkit::View& view) {
    const SkPoint origin = view.originInSurface();
    return SkRect::MakeXYWH(origin.x(), origin.y(), view.size().width(), view.size().height())
        .contains(at.x(), at.y());
  };
  return std::any_of(tiles_.begin(), tiles_.end(),
                     [&contains](const auto& each) { return contains(*each.second); }) ||
         std::any_of(fileTiles_.begin(), fileTiles_.end(),
                     [&contains](const auto& each) { return contains(*each.second); }) ||
         (bar_->visible() && contains(*bar_));
}

void Home::track(const toolkit::TouchEvent& event) {
  using Phase = toolkit::TouchPhase;
  if (event.phase == Phase::Down) {
    if (!press_ && folder_ && !onTile(event.position)) {
      press_ = event.id;
      pressAt_ = event.position;
      pressTimer_ = after(kLongPress, [this] {
        pressTimer_.reset();
        press_.reset();
        // The release that follows is neither a tap nor a swipe.
        if (toolkit::ViewHost* target = host()) {
          target->cancelTouches(*this);
        }
        emptyMenu();
      });
    }
    return;
  }
  if (press_ != event.id) {
    return;
  }
  const SkPoint moved = event.position - pressAt_;
  if (event.phase != Phase::Motion || std::hypot(moved.x(), moved.y()) > kSlop) {
    press_.reset();
    pressTimer_.reset();
  }
}

bool Home::intercept(const toolkit::TouchEvent& event) {
  track(event);
  return false;
}

toolkit::EventResult Home::handle(const toolkit::TouchEvent& event) {
  // Only touches that no child takes: empty space.
  if (!folder_) {
    return toolkit::EventResult::Ignored;
  }
  track(event);
  return toolkit::EventResult::Handled;
}

bool Home::contextRequested(SkPoint point) {
  if (!folder_ || onTile(point)) {
    return false;
  }
  emptyMenu();
  return true;
}

}  // namespace veyrune::interface
