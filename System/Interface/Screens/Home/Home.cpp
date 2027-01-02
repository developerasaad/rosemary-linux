// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Screens/Home/Home.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <utility>

#include "Interface/Components/ContextArea.h"
#include "Interface/Components/DragPreview.h"
#include "Interface/Components/Icon.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/NameEditor.h"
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
constexpr float kEmblem = 18;
constexpr const char* kTrash = "trash:";
constexpr float kPendingCut = 0.45F;
constexpr float kSelectionAlpha = 0.25F;
constexpr float kSelectionRadius = 16;
constexpr float kTargetAlpha = 0.35F;
// The mark of where a dragged item would go.
constexpr float kInsertWidth = 3;
constexpr float kInsertHeight = 64;
// An item being named that is not made yet.
constexpr const char* kNewItem = "veyrune-new:";

std::unique_ptr<toolkit::Grid> screenGrid() {
  return std::make_unique<toolkit::Grid>(Home::kColumns, Home::kRowHeight, 0.0F,
                                         toolkit::Insets::all(kPadding));
}

}  // namespace

// A file on home: a tile that also shows that it is selected, that a drag would
// drop into it, and that it is a link.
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
  void setDropTarget(bool target) {
    if (target != dropTarget_) {
      dropTarget_ = target;
      invalidate();
    }
  }
  void setEmblem(sk_sp<SkImage> emblem) {
    if (emblem != emblem_) {
      emblem_ = std::move(emblem);
      invalidate();
    }
  }
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override {
    if (selected_) {
      toolkit::fillRect(
          canvas, localBounds().makeInset(2, 2), kSelectionRadius,
          toolkit::withAlpha(appearance.color(toolkit::ColorRole::Accent), kSelectionAlpha));
    }
    if (dropTarget_) {
      const SkColor accent = appearance.color(toolkit::ColorRole::Accent);
      toolkit::fillRect(canvas, localBounds().makeInset(2, 2), kSelectionRadius,
                        toolkit::withAlpha(accent, kTargetAlpha));
      toolkit::strokeRect(canvas, localBounds().makeInset(2, 2), kSelectionRadius, accent, 2);
    }
    toolkit::Button::paint(canvas, appearance);
    const SkRect icon = iconArea(appearance);
    toolkit::drawImage(
        canvas, emblem_,
        SkRect::MakeXYWH(icon.left() - 2, icon.bottom() - kEmblem + 2, kEmblem, kEmblem));
  }

 private:
  bool selected_ = false;
  bool dropTarget_ = false;
  sk_sp<SkImage> emblem_;
};

// Holds the pages, the dots and the selection bar, which home places.
class Home::Page final : public toolkit::View {
 protected:
  void layoutChildren(const toolkit::Appearance&) override {}
};

// Holds the pages where home places them, clipped to the room they have.
class Home::Viewport final : public toolkit::View {
 public:
  bool clipsChildren() const override { return true; }

 protected:
  void layoutChildren(const toolkit::Appearance&) override {}
};

Home::Home(Context& context, float topInset, float bottomInset,
           std::function<void(const std::string&)> open, Files files)
    : context_(context),
      topInset_(topInset),
      bottomInset_(bottomInset),
      open_(std::move(open)),
      files_(std::move(files)) {
  area_ = &emplace<toolkit::ContextArea>([this](SkPoint point) { emptyMenu(point); },
                                         [this](SkPoint point) { return emptyAt(point); });
  Page& page = area_->setContent(std::make_unique<Page>());
  viewport_ = &page.emplace<Viewport>();
  carousel_ = &viewport_->emplace<toolkit::Carousel>();
  dots_ = &page.emplace<toolkit::ScreenIndicator>();
  bar_ = &page.emplace<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 24.0F,
                                       toolkit::Insets::symmetric(12, 6));
  auto& row = bar_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 4.0F);
  count_ = &row.emplace<toolkit::Label>("", toolkit::TextRole::Label);
  count_->setFlex(1);
  count_->setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  const auto action = [&row](const char* title, std::function<void()> act) {
    auto& button = row.emplace<toolkit::Button>(title, toolkit::ButtonStyle::Plain);
    button.setOnClick(std::move(act));
    return &button;
  };
  cut_ = action("Cut", [this] {
    files_.setClipboard({.cut = true, .uris = selected()});
    back();
  });
  copy_ = action("Copy", [this] {
    files_.setClipboard({.cut = false, .uris = selected()});
    back();
  });
  remove_ = action("Trash", [this] {
    const std::vector<services::FileEntry> chosen = selectedEntries();
    const bool permanently = !services::applies(services::FileAction::Trash, actionContext(chosen));
    back();
    trash(chosen, permanently);
  });
  action("Done", [this] { back(); });
  bar_->setVisible(false);
  names_ = &emplace<toolkit::NameEditor>();
  carousel_->setOnScreenChanged([this](int shown) {
    dots_->setScreens(shown, carousel_->screenCount());
    changed();
  });
  subscription_ = context_.applications.changed().connect([this] { refresh(); });
  if (const std::optional<std::string> path = services::homeScreenFolder()) {
    folder_ = std::make_unique<services::Folder>(context_.loop, services::Folder::Kind::Directory,
                                                 services::uriFromPath(*path));
    folderChanged_ = folder_->changed().connect([this] { readFiles(); });
  }
  preferencesChanged_ = context_.preferences.changed().connect([this] {
    readFiles();
    if (!naming_ && order() != shownOrder_) {
      outdated_ = true;
      requestLayout();
    }
  });
  // The Trash icon shows whether anything is in Trash.
  trash_ = std::make_unique<services::Folder>(context_.loop, services::Folder::Kind::Trash);
  trashChanged_ = trash_->changed().connect([this] {
    if (trashFull() != shownFull_) {
      refresh();
    }
  });
  refresh();
}

Home::~Home() = default;

bool Home::trashFull() const {
  return trash_ && trash_->contents() && !trash_->contents()->entries.empty();
}

void Home::refresh() {
  shownFull_ = trashFull();
  std::vector<Entry> entries;
  if (const auto& installed = context_.applications.entries()) {
    for (const services::ApplicationEntry& entry : *installed) {
      std::string icon = entry.iconName;
      if (entry.destination == kTrash && shownFull_) {
        icon = "user-trash-full";
      }
      entries.push_back(
          {entry.id, entry.name, std::move(icon), entry.startupClass, entry.destination});
    }
  }
  if (entries != entries_) {
    entries_ = std::move(entries);
  }
  outdated_ = true;
  requestLayout();
}

void Home::readFiles() {
  if (naming_) {
    // The tiles stay as they are while a name is edited, unless the item is gone.
    if (*naming_ != kNewItem && folder_ && folder_->contents()) {
      const std::vector<services::FileEntry>& listed = folder_->contents()->entries;
      if (std::none_of(listed.begin(), listed.end(),
                       [this](const services::FileEntry& each) { return each.uri == *naming_; })) {
        if (context_.message) {
          context_.message("It was renamed or removed");
        }
        names_->cancel();
      }
    }
    return;
  }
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
  const bool chose = !chosen_.empty();
  std::erase_if(chosen_, [this](const std::string& uri) { return !file(uri); });
  if (selecting_ && chose && chosen_.empty()) {
    selecting_ = false;
    showSelection();
  }
  outdated_ = true;
  requestLayout();
}

std::vector<Home::Tile> Home::tiles() const {
  std::vector<Tile> found;
  for (const Entry& entry : entries_) {
    Tile tile{
        .id = entry.id, .name = entry.name, .startupClass = entry.startupClass, .icon = nullptr};
    if (const auto image = images_.find(entry.id); image != images_.end()) {
      tile.icon = image->second;
    }
    const auto button = tiles_.find(entry.id);
    const auto at = std::find(shownOrder_.begin(), shownOrder_.end(), entry.id);
    if (button != tiles_.end() && capacity_ > 0 && at != shownOrder_.end() &&
        static_cast<int>(at - shownOrder_.begin()) / capacity_ == carousel_->screen()) {
      const SkPoint origin = button->second->originInSurface();
      tile.area = button->second->iconArea(appearance()).makeOffset(origin.x(), origin.y()).round();
    }
    found.push_back(std::move(tile));
  }
  return found;
}

std::vector<std::string> Home::order() const {
  std::vector<std::string> keys;
  for (const Entry& entry : entries_) {
    keys.push_back(entry.id);
  }
  for (const services::FileEntry& entry : fileEntries_) {
    keys.push_back(entry.uri);
  }
  // Those the user placed first, as placed; the rest after them as they come.
  const std::vector<std::string>& saved = context_.preferences.state().homeOrder;
  std::map<std::string_view, std::size_t> rank;
  for (std::size_t i = 0; i < saved.size(); ++i) {
    rank.emplace(saved[i], i);
  }
  const auto placed = [&rank, &saved](const std::string& key) {
    const auto found = rank.find(key);
    return found == rank.end() ? saved.size() : found->second;
  };
  std::stable_sort(keys.begin(), keys.end(),
                   [&placed](const std::string& left, const std::string& right) {
                     return placed(left) < placed(right);
                   });
  return keys;
}

void Home::moveItems(const std::vector<std::string>& moved, std::size_t index) {
  std::vector<std::string> keys = order();
  // The item before which they go, among those that stay.
  std::string before;
  for (std::size_t i = index; i < keys.size() && before.empty(); ++i) {
    if (std::find(moved.begin(), moved.end(), keys[i]) == moved.end()) {
      before = keys[i];
    }
  }
  std::erase_if(keys, [&moved](const std::string& key) {
    return std::find(moved.begin(), moved.end(), key) != moved.end();
  });
  keys.insert(std::find(keys.begin(), keys.end(), before), moved.begin(), moved.end());
  context_.preferences.update(
      [&keys](services::PreferenceState& state) { state.homeOrder = keys; });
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
  area_->arrange(localBounds(), appearance);
  const float width = size().width();
  // While a name is edited the pages keep their layout above the keyboard, and
  // move up as far as the name needs.
  if (!naming_) {
    restHeight_ = size().height();
  }
  const float height = std::max(restHeight_, size().height()) - bottomInset_;
  const SkRect area = SkRect::MakeLTRB(0, topInset_ + 8, width, std::max(height - 32, topInset_));
  const float room = std::min(area.height(), std::max(size().height() - area.top(), 0.0F));
  viewport_->arrange(SkRect::MakeXYWH(area.left(), area.top(), area.width(), room), appearance);
  carousel_->arrange(SkRect::MakeWH(area.width(), area.height()), appearance);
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
    carousel_->arrange(SkRect::MakeWH(area.width(), area.height()), appearance);
    changed();
  }
  if (naming_) {
    if (const auto tile = fileTiles_.find(*naming_); tile != fileTiles_.end()) {
      const float bottom = tile->second->originInSurface().y() - carousel_->originInSurface().y() +
                           tile->second->size().height();
      const float up = std::max(bottom + 8 - room, 0.0F);
      carousel_->arrange(SkRect::MakeXYWH(0, -up, area.width(), area.height()), appearance);
    }
  }
  names_->setInsets(topInset_, 0);
  names_->arrange(localBounds(), appearance);
}

void Home::rebuild() {
  tiles_.clear();
  fileTiles_.clear();
  carousel_->clearChildren();
  shownOrder_ = order();
  // Images of items that went are not kept.
  std::erase_if(images_, [this](const auto& each) {
    return std::find(shownOrder_.begin(), shownOrder_.end(), each.first) == shownOrder_.end();
  });
  std::erase_if(icons_, [this](const auto& each) {
    return std::find(shownOrder_.begin(), shownOrder_.end(), each.first) == shownOrder_.end();
  });
  toolkit::Grid* grid = nullptr;
  const auto cell = [this, &grid](std::size_t index) -> toolkit::Grid& {
    if (index % static_cast<std::size_t>(capacity_) == 0) {
      grid = &carousel_->addScreen(screenGrid());
    }
    return *grid;
  };
  bool linked = false;
  for (std::size_t i = 0; i < shownOrder_.size(); ++i) {
    const std::string& key = shownOrder_[i];
    const auto application = std::find_if(entries_.begin(), entries_.end(),
                                          [&key](const Entry& each) { return each.id == key; });
    if (application != entries_.end()) {
      const Entry& entry = *application;
      toolkit::Button& button =
          cell(i).emplace<toolkit::Button>(entry.name, toolkit::ButtonStyle::Tile);
      button.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
      button.setOnClick([this, id = entry.id] {
        const auto open = open_;
        open(id);
      });
      if (entry.destination == kTrash) {
        button.setOnMenu([this, id = entry.id](SkPoint point) { trashMenu(id, point); });
      }
      button.setOnDrag([this, id = entry.id](int touch) { dragApplication(id, touch); });
      // Its last image until the one asked for arrives, so that nothing blinks.
      if (const auto known = images_.find(entry.id); known != images_.end()) {
        button.setIcon(known->second);
      }
      button.setIconShown(!hidden(entry));
      tiles_[entry.id] = &button;
      context_.images.application(icons_[entry.id], entry.icon,
                                  appearance().metrics.iconApplication, appearance().dark,
                                  [this, id = entry.id](sk_sp<SkImage> image) {
                                    if (const auto found = tiles_.find(id); found != tiles_.end()) {
                                      found->second->setIcon(image);
                                      if (images_[id] != image) {
                                        images_[id] = std::move(image);
                                        changed();
                                      }
                                    }
                                  });
      continue;
    }
    const services::FileEntry* entry = file(key);
    if (!entry) {
      continue;
    }
    FileTile& tile = cell(i).emplace<FileTile>(entry->name);
    tile.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    tile.setOnClick([this, uri = entry->uri] { tapFile(uri); });
    tile.setOnMenu([this, uri = entry->uri](SkPoint point) { menuFile(uri, point); });
    tile.setOnDrag([this, uri = entry->uri](int touch) { dragFile(uri, touch); });
    if (const auto known = images_.find(entry->uri); known != images_.end()) {
      tile.setIcon(known->second);
    }
    if (entry->link) {
      tile.setEmblem(link_);
      linked = true;
    }
    fileTiles_[entry->uri] = &tile;
    showIcon(*entry);
  }
  if (linked) {
    context_.images.packaged(linkSlot_, "emblem/symlink", kEmblem, appearance().dark,
                             [this](sk_sp<SkImage> image) {
                               link_ = std::move(image);
                               for (const services::FileEntry& entry : fileEntries_) {
                                 const auto found = fileTiles_.find(entry.uri);
                                 if (entry.link && found != fileTiles_.end()) {
                                   found->second->setEmblem(link_);
                                 }
                               }
                             });
  }
  markFiles();
  showSelection();
  int page = std::min(carousel_->screen(), std::max(carousel_->screenCount() - 1, 0));
  // The page of the item being named.
  if (naming_) {
    const auto at = std::find(shownOrder_.begin(), shownOrder_.end(), *naming_);
    if (at != shownOrder_.end()) {
      page = static_cast<int>(at - shownOrder_.begin()) / capacity_;
    }
  }
  carousel_->setScreen(page, false);
  dots_->setScreens(carousel_->screen(), carousel_->screenCount());
}

const services::FileEntry* Home::file(const std::string& uri) const {
  const auto found =
      std::find_if(fileEntries_.begin(), fileEntries_.end(),
                   [&uri](const services::FileEntry& each) { return each.uri == uri; });
  return found == fileEntries_.end() ? nullptr : &*found;
}

std::vector<services::FileEntry> Home::selectedEntries() const {
  std::vector<services::FileEntry> entries;
  for (const services::FileEntry& entry : fileEntries_) {
    if (chosen_.contains(entry.uri)) {
      entries.push_back(entry);
    }
  }
  return entries;
}

std::vector<std::string> Home::selected() const { return {chosen_.begin(), chosen_.end()}; }

std::string Home::folderUri() const { return folder_ ? folder_->uri() : std::string(); }

services::ActionContext Home::actionContext(std::vector<services::FileEntry> items) const {
  const bool writable = folder_ && folder_->contents() && folder_->contents()->canWrite;
  const bool clipboard =
      files_.clipboard && files_.clipboard() && !files_.clipboard()->uris.empty();
  services::ActionContext context{.location = services::Location::Home,
                                  .items = std::move(items),
                                  .writable = writable,
                                  .clipboard = clipboard,
                                  .listed = !fileEntries_.empty(),
                                  .folder = folderUri()};
  if (clipboard) {
    context.clipboardUris = files_.clipboard()->uris;
    context.clipboardCut = files_.clipboard()->cut;
  }
  return context;
}

void Home::markFiles() {
  const std::optional<foundation::FileSelection>* clipboard =
      files_.clipboard ? &files_.clipboard() : nullptr;
  for (const auto& [uri, tile] : fileTiles_) {
    tile->setSelected(chosen_.contains(uri));
    tile->setDropTarget(marked_ && marked_->key == uri);
    tile->setTitleShown(!naming_ || *naming_ != uri);
    const bool cut = clipboard && *clipboard && (*clipboard)->cut &&
                     std::find((*clipboard)->uris.begin(), (*clipboard)->uris.end(), uri) !=
                         (*clipboard)->uris.end();
    tile->setOpacity(cut || dragged_.contains(uri) ? kPendingCut : 1.0F);
  }
  for (const auto& [id, tile] : tiles_) {
    tile->setOpacity(dragged_.contains(id) ? kPendingCut : 1.0F);
  }
}

void Home::showSelection() {
  bar_->setVisible(selecting_);
  dots_->setVisible(!selecting_);
  if (selectingChanged_) {
    selectingChanged_();
  }
  count_->setText(std::to_string(chosen_.size()) + " selected");
  const services::ActionContext chosen = actionContext(selectedEntries());
  cut_->setVisible(services::applies(services::FileAction::Cut, chosen));
  copy_->setVisible(services::applies(services::FileAction::Copy, chosen));
  const bool trashable = services::applies(services::FileAction::Trash, chosen);
  remove_->setTitle(trashable ? "Trash" : "Delete");
  remove_->setVisible(trashable || services::applies(services::FileAction::Delete, chosen));
}

void Home::clipboardChanged() { markFiles(); }

bool Home::back() {
  if (naming_) {
    names_->cancel();
    return true;
  }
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

void Home::beginSelection(std::set<std::string> files) {
  selecting_ = true;
  chosen_ = std::move(files);
  markFiles();
  showSelection();
  requestLayout();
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

void Home::menuFile(const std::string& uri, SkPoint point) {
  if (!selecting_) {
    fileMenu(uri, point);
  } else if (chosen_.contains(uri)) {
    selectionMenu(uri, point);
  } else {
    // Marked first, so that a menu never acts on more than it shows.
    tapFile(uri);
  }
}

void Home::dragApplication(const std::string& id, int touch) {
  const auto tile = tiles_.find(id);
  if (tile == tiles_.end() || selecting_) {
    return;
  }
  toolkit::DragContent content;
  content.formats = {{toolkit::kHomeDragType, id}};
  content.movable = true;
  const auto image = images_.find(id);
  toolkit::setItemPreview(content, image == images_.end() ? nullptr : image->second, 1,
                          appearance());
  // A drag that this one replaces ends after the marks for this one are set.
  content.ended = [this, alive = std::weak_ptr<const bool>(alive_), drag = ++drags_] {
    if (!alive.expired() && drag == drags_) {
      dragged_.clear();
      markFiles();
    }
  };
  dragged_ = {id};
  markFiles();
  if (toolkit::ViewHost* target = host()) {
    target->startDrag(*tile->second, touch, std::move(content));
  }
}

void Home::dragFile(const std::string& uri, int touch) {
  const auto tile = fileTiles_.find(uri);
  const services::FileEntry* entry = file(uri);
  if (tile == fileTiles_.end() || !entry) {
    return;
  }
  const std::vector<services::FileEntry> chosen = selecting_ && chosen_.contains(uri)
                                                      ? selectedEntries()
                                                      : std::vector<services::FileEntry>{*entry};
  toolkit::DragContent content = fileDrag(chosen);
  const auto image = images_.find(uri);
  toolkit::setItemPreview(content, image == images_.end() ? nullptr : image->second, chosen.size(),
                          appearance());
  // A drag that this one replaces ends after the marks for this one are set.
  content.ended = [this, alive = std::weak_ptr<const bool>(alive_), drag = ++drags_] {
    if (!alive.expired() && drag == drags_) {
      dragged_.clear();
      markFiles();
    }
  };
  dragged_.clear();
  for (const services::FileEntry& each : chosen) {
    dragged_.insert(each.uri);
  }
  markFiles();
  if (toolkit::ViewHost* target = host()) {
    target->startDrag(*tile->second, touch, std::move(content));
  }
}

std::function<std::optional<SkRect>()> Home::fileAnchor(const std::string& uri) const {
  return [this, uri]() -> std::optional<SkRect> {
    const auto found = fileTiles_.find(uri);
    return found == fileTiles_.end() ? std::nullopt
                                     : std::optional(found->second->boundsInSurface());
  };
}

void Home::show(std::vector<toolkit::MenuItem> items, std::function<std::optional<SkRect>()> anchor,
                SkPoint point, const std::string& key) {
  context_.menus.show({.items = std::move(items),
                       .placement = toolkit::MenuPlacement::Context,
                       .anchor = std::move(anchor),
                       .point = point,
                       .owner = std::weak_ptr<const void>(alive_),
                       .key = key});
}

void Home::trash(const std::vector<services::FileEntry>& entries, bool permanently) {
  std::vector<std::string> uris;
  for (const services::FileEntry& entry : entries) {
    uris.push_back(entry.uri);
  }
  if (uris.empty() || !files_.commands) {
    return;
  }
  if (permanently) {
    files_.commands->remove(uris, describeSelection(entries));
  } else {
    files_.commands->trash(uris);
  }
}

void Home::fileMenu(const std::string& uri, SkPoint point) {
  const services::FileEntry* found = file(uri);
  if (!found || !files_.commands) {
    return;
  }
  const services::FileEntry entry = *found;
  using Action = services::FileAction;
  const services::ActionContext acting = actionContext({entry});
  FileMenu menu(acting);
  if (files_.commands->canOpen(entry)) {
    menu.add(Action::Open, [this, entry] { files_.commands->open(entry); });
  }
  menu.add(Action::OpenWith, files_.commands->openWithItems(entry));
  // Home shows the folder that holds its files, so only a link has somewhere
  // else to show.
  if (services::applies(Action::Locate, acting)) {
    menu.item({.label = "Show original",
               .icon = "action/reveal-in-folder",
               .activate = [this, entry] { locate(entry); }});
  }
  menu.separator();
  menu.add(Action::Select, [this, uri] { beginSelection({uri}); });
  menu.add(Action::Cut, [this, uri] { files_.setClipboard({.cut = true, .uris = {uri}}); });
  menu.add(Action::Copy, [this, uri] { files_.setClipboard({.cut = false, .uris = {uri}}); });
  menu.add(Action::Paste, [this, uri] {
    if (const auto& clipboard = files_.clipboard()) {
      files_.commands->paste(*clipboard, uri);
    }
  });
  menu.add(Action::Duplicate, [this, uri] { files_.commands->duplicate({uri}); });
  menu.add(Action::Rename, [this, entry] { editName(entry, false); });
  menu.separator();
  menu.add(Action::Trash, [this, entry] { trash({entry}, false); });
  menu.add(Action::Delete, [this, entry] { trash({entry}, true); });
  menu.separator();
  menu.add(Action::Properties, [this, uri] { files_.show("properties:" + uri); });
  show(menu.take(), fileAnchor(uri), point, "file " + uri);
}

void Home::locate(const services::FileEntry& entry) {
  services::runInThread<std::string>(
      cancellable_.get(),
      [path = services::pathFromUri(entry.uri).value_or(std::string())] {
        char real[PATH_MAX];
        return realpath(path.c_str(), real) ? std::string(real) : std::string();
      },
      [this](std::string& target) {
        if (target.empty()) {
          if (context_.message) {
            context_.message("What it points to is gone");
          }
        } else {
          files_.show("reveal:" + services::uriFromPath(target));
        }
      });
}

void Home::selectionMenu(const std::string& at, SkPoint point) {
  const std::vector<services::FileEntry> chosen = selectedEntries();
  if (chosen.empty() || !files_.commands) {
    return;
  }
  using Action = services::FileAction;
  const std::vector<std::string> uris = selected();
  const services::FileEntry first = chosen.front();
  FileMenu menu(actionContext(chosen));
  if (chosen.size() == 1 && files_.commands->canOpen(first)) {
    menu.add(Action::Open, [this, first] {
      back();
      files_.commands->open(first);
    });
    menu.add(Action::OpenWith, files_.commands->openWithItems(first));
  }
  menu.separator();
  menu.add(Action::Cut, [this, uris] {
    back();
    files_.setClipboard({.cut = true, .uris = uris});
  });
  menu.add(Action::Copy, [this, uris] {
    back();
    files_.setClipboard({.cut = false, .uris = uris});
  });
  menu.add(Action::Paste, [this, uri = first.uri] {
    back();
    if (const auto& clipboard = files_.clipboard()) {
      files_.commands->paste(*clipboard, uri);
    }
  });
  menu.add(Action::Duplicate, [this, uris] {
    back();
    files_.commands->duplicate(uris);
  });
  menu.add(Action::Rename, [this, first] { editName(first, false); });
  menu.separator();
  menu.add(Action::Trash, [this, chosen] {
    back();
    trash(chosen, false);
  });
  menu.add(Action::Delete, [this, chosen] {
    back();
    trash(chosen, true);
  });
  menu.separator();
  menu.add(Action::Properties, [this, uri = first.uri] {
    back();
    files_.show("properties:" + uri);
  });
  show(menu.take(), fileAnchor(at), point, "selection");
}

void Home::emptyMenu(SkPoint point) {
  if (!folder_ || !files_.commands) {
    return;
  }
  using Action = services::FileAction;
  FileMenu menu(actionContext({}));
  const std::string folder = folder_->uri();
  menu.add(Action::Paste, [this, folder] {
    if (const auto& clipboard = files_.clipboard()) {
      files_.commands->paste(*clipboard, folder);
    }
  });
  menu.add(Action::NewFolder, [this] { create(true); });
  menu.add(Action::NewFile, [this] { create(false); });
  menu.separator();
  menu.add(Action::SelectAll, [this] {
    std::set<std::string> all;
    for (const services::FileEntry& entry : fileEntries_) {
      all.insert(entry.uri);
    }
    beginSelection(std::move(all));
  });
  menu.separator();
  menu.item({.label = "Open in Files",
             .icon = "action/reveal-in-folder",
             .activate = [this, folder] { files_.show(folder); }});
  const SkRect at = boundsInSurface();
  show(menu.take(), [at] { return std::optional(at); }, point, "home");
}

void Home::create(bool folder) {
  if (!folder_) {
    return;
  }
  names_->cancel();
  std::vector<std::string> taken;
  for (const services::FileEntry& each : fileEntries_) {
    taken.push_back(each.name);
  }
  const services::FileEntry entry = services::draftEntry(
      kNewItem, services::unusedName(folder ? "New folder" : "New file.txt", taken), folder);
  fileEntries_.push_back(entry);
  editName(entry, true);
}

void Home::editName(const services::FileEntry& entry, bool creating) {
  if (!folder_ || !files_.commands) {
    return;
  }
  names_->cancel();
  back();
  std::vector<std::string> taken;
  if (folder_->contents()) {
    for (const services::FileEntry& each : folder_->contents()->entries) {
      if (each.uri != entry.uri) {
        taken.push_back(each.name);
      }
    }
  }
  const bool windows = folder_->contents() && folder_->contents()->windowsNames;
  naming_ = entry.uri;
  outdated_ = outdated_ || creating;
  markFiles();
  requestLayout();
  if (namingChanged_) {
    namingChanged_(true);
  }
  const std::weak_ptr<const bool> alive = alive_;
  names_->edit({.initial = entry.name,
                .selected = services::stemLength(entry.name, entry.folder),
                .centred = true,
                .problem =
                    [taken, windows](const std::string& name) {
                      return services::nameProblem(name, taken, windows);
                    },
                .commit =
                    [this, alive, entry, creating](const std::string& name) {
                      if (alive.expired()) {
                        return;
                      }
                      if (creating) {
                        files_.commands->create(folderUri(), entry.folder, name);
                        return;
                      }
                      files_.commands->rename(entry.uri, name);
                      // The item keeps its place under its new name, and under
                      // the old one should the rename fail.
                      const std::optional<std::string> path = services::pathFromUri(entry.uri);
                      std::vector<std::string> keys = context_.preferences.state().homeOrder;
                      if (path && std::find(keys.begin(), keys.end(), entry.uri) != keys.end()) {
                        const std::string renamed =
                            services::uriFromPath(services::join(services::parentOf(*path), name));
                        std::erase(keys, renamed);
                        keys.insert(std::next(std::find(keys.begin(), keys.end(), entry.uri)),
                                    renamed);
                        context_.preferences.update(
                            [&keys](services::PreferenceState& state) { state.homeOrder = keys; });
                      }
                    },
                .commitUnchanged = creating,
                .ended =
                    [this, alive] {
                      if (!alive.expired()) {
                        finishNaming();
                      }
                    },
                .anchor = [this, alive]() -> std::optional<SkRect> {
                  if (alive.expired() || !naming_) {
                    return std::nullopt;
                  }
                  const auto tile = fileTiles_.find(*naming_);
                  if (tile == fileTiles_.end()) {
                    return std::nullopt;
                  }
                  const SkPoint origin = tile->second->originInSurface();
                  return tile->second->labelArea(appearance()).makeOffset(origin.x(), origin.y());
                },
                .changed =
                    [this, alive, entry](const std::string& name) {
                      if (!alive.expired()) {
                        previewName(entry, name);
                      }
                    }});
}

void Home::previewName(const services::FileEntry& entry, const std::string& name) {
  const auto shown =
      std::find_if(fileEntries_.begin(), fileEntries_.end(),
                   [&entry](const services::FileEntry& each) { return each.uri == entry.uri; });
  // A name not yet typed says nothing of what the item will be.
  if (shown == fileEntries_.end() || name.empty()) {
    return;
  }
  services::FileEntry named = services::renamed(entry, name);
  shown->mime = std::move(named.mime);
  shown->icons = std::move(named.icons);
  showIcon(*shown);
}

void Home::showIcon(const services::FileEntry& entry) {
  context_.images.file(icons_[entry.uri], entry.icons, appearance().metrics.iconApplication,
                       appearance().dark, [this, uri = entry.uri](sk_sp<SkImage> image) {
                         if (const auto found = fileTiles_.find(uri); found != fileTiles_.end()) {
                           images_[uri] = image;
                           found->second->setIcon(std::move(image));
                         }
                       });
}

void Home::endNaming() {
  if (naming_) {
    names_->cancel();
  }
}

void Home::finishNaming() {
  const bool created = naming_ == kNewItem;
  naming_.reset();
  if (created) {
    std::erase_if(fileEntries_,
                  [](const services::FileEntry& each) { return each.uri == kNewItem; });
    // The next one to be made is another file.
    images_.erase(kNewItem);
    outdated_ = true;
  }
  markFiles();
  readFiles();
  requestLayout();
  if (namingChanged_) {
    namingChanged_(false);
  }
}

std::size_t Home::indexAt(SkPoint surface) const {
  if (carousel_->children().empty()) {
    return 0;
  }
  const toolkit::View& page = *carousel_->children()[static_cast<std::size_t>(carousel_->screen())];
  const SkPoint at = surface - page.originInSurface();
  const float cellWidth = std::max((page.size().width() - 2 * kPadding) / kColumns, 1.0F);
  const int column = std::clamp(static_cast<int>((at.x() - kPadding) / cellWidth), 0, kColumns - 1);
  const int row = std::max(static_cast<int>((at.y() - kPadding) / kRowHeight), 0);
  const int index = carousel_->screen() * capacity_ + row * kColumns + column;
  return std::min(static_cast<std::size_t>(std::max(index, 0)), shownOrder_.size());
}

std::optional<Home::Target> Home::targetAt(const toolkit::Drag& drag, SkPoint surface) const {
  const bool files = drag.offers(toolkit::kFileDragType) || drag.offers(toolkit::kUriDragType);
  const bool item = drag.offers(toolkit::kHomeDragType);
  const auto over = [surface](const toolkit::View& view) {
    return view.boundsInSurface().contains(surface.x(), surface.y());
  };
  // The selection's bar covers what is below it.
  if ((!files && !item) || naming_ || !over(*viewport_) || (bar_->visible() && over(*bar_))) {
    return std::nullopt;
  }
  if (files) {
    for (const auto& [uri, tile] : fileTiles_) {
      const services::FileEntry* entry = file(uri);
      if (entry && entry->folder && !dragged_.contains(uri) && over(*tile)) {
        return Target{.kind = Target::Kind::Folder, .key = uri};
      }
    }
    for (const Entry& entry : entries_) {
      const auto tile = tiles_.find(entry.id);
      if (entry.destination == kTrash && tile != tiles_.end() && over(*tile->second)) {
        return Target{.kind = Target::Kind::Trash, .key = entry.id};
      }
    }
    // What is on home already moves among the items; the rest comes onto it.
    const std::vector<std::string> uris = droppedFiles(drag);
    const bool here = !uris.empty() ? services::alreadyIn(uris, folderUri()) : !dragged_.empty();
    if (!here) {
      return Target{.kind = Target::Kind::Desktop, .key = {}, .index = indexAt(surface)};
    }
  }
  return Target{.kind = Target::Kind::Order, .key = {}, .index = indexAt(surface)};
}

void Home::mark(const std::optional<Target>& target) {
  // A drag reports every motion; only a change is drawn.
  if (marked_ == target) {
    return;
  }
  marked_ = target;
  markFiles();
  invalidate();
}

std::optional<toolkit::DragAction> Home::dragOver(const toolkit::Drag& drag, SkPoint point) {
  const std::optional<Target> target = targetAt(drag, originInSurface() + point);
  if (!target) {
    mark(std::nullopt);
    return std::nullopt;
  }
  const bool movable = drag.offers(toolkit::kFileDragType) && drag.moveAllowed;
  toolkit::DragAction action = movable ? toolkit::DragAction::Move : toolkit::DragAction::Copy;
  switch (target->kind) {
    case Target::Kind::Trash:
      // A move would have another program delete what it dragged.
      action = movable ? toolkit::DragAction::Move : toolkit::DragAction::None;
      break;
    case Target::Kind::Order:
      action = drag.moveAllowed && (movable || drag.offers(toolkit::kHomeDragType))
                   ? toolkit::DragAction::Move
                   : toolkit::DragAction::Copy;
      break;
    case Target::Kind::Folder:
    case Target::Kind::Desktop: {
      const std::string folder = target->kind == Target::Kind::Folder ? target->key : folderUri();
      const std::vector<std::string> uris = droppedFiles(drag);
      if (folder.empty() || !files_.commands ||
          (!uris.empty() && !services::canPutInto(uris, folder))) {
        action = toolkit::DragAction::None;
      }
      break;
    }
  }
  mark(action == toolkit::DragAction::None ? std::nullopt : target);
  return action;
}

void Home::dragLeft() { mark(std::nullopt); }

void Home::dropped(const toolkit::Drag& drag, SkPoint point) {
  const std::optional<Target> target = targetAt(drag, originInSurface() + point);
  mark(std::nullopt);
  if (!target) {
    return;
  }
  const std::vector<std::string> uris = droppedFiles(drag);
  const bool movable = drag.offers(toolkit::kFileDragType) && drag.moveAllowed;
  switch (target->kind) {
    case Target::Kind::Order:
      if (!uris.empty()) {
        moveItems(uris, target->index);
      } else if (drag.type == toolkit::kHomeDragType) {
        moveItems({drag.data}, target->index);
      }
      return;
    case Target::Kind::Trash:
      if (files_.commands && movable && !uris.empty()) {
        files_.commands->trash(uris);
      }
      return;
    case Target::Kind::Folder:
      if (files_.commands && !uris.empty()) {
        files_.commands->drop(uris, target->key, movable);
      }
      return;
    case Target::Kind::Desktop:
      if (files_.commands && !uris.empty() && folder_) {
        files_.commands->drop(uris, folder_->uri(), movable);
      } else if (context_.message) {
        context_.message("Only files on this device can be dropped here");
      }
      return;
  }
}

void Home::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  if (!marked_ || marked_->kind != Target::Kind::Order || carousel_->children().empty() ||
      capacity_ <= 0) {
    return;
  }
  // A line before the cell that the dragged item would take.
  const int slot = static_cast<int>(marked_->index) - carousel_->screen() * capacity_;
  if (slot < 0 || slot > capacity_) {
    return;
  }
  const toolkit::View& page = *carousel_->children()[static_cast<std::size_t>(carousel_->screen())];
  const SkPoint origin = page.originInSurface() - originInSurface();
  const float cellWidth = (page.size().width() - 2 * kPadding) / kColumns;
  const float x = origin.x() + kPadding + static_cast<float>(slot % kColumns) * cellWidth;
  const float y = origin.y() + kPadding + static_cast<float>(slot / kColumns) * kRowHeight;
  toolkit::fillRect(canvas,
                    SkRect::MakeXYWH(x - kInsertWidth / 2, y + 4, kInsertWidth, kInsertHeight),
                    kInsertWidth / 2, appearance.color(toolkit::ColorRole::Accent));
}

// Trash is a launcher with something of its own to offer.
void Home::trashMenu(const std::string& id, SkPoint point) {
  using Action = services::FileAction;
  FileMenu menu({.location = services::Location::Trash, .trashEmpty = !trashFull()});
  menu.item(actionItem(Action::Open, [this, id] {
    const auto open = open_;
    open(id);
  }));
  menu.add(Action::EmptyTrash, [this] {
    if (files_.commands) {
      files_.commands->emptyTrash();
    }
  });
  show(
      menu.take(),
      [this, id]() -> std::optional<SkRect> {
        const auto found = tiles_.find(id);
        return found == tiles_.end() ? std::nullopt
                                     : std::optional(found->second->boundsInSurface());
      },
      point, "trash");
}

bool Home::emptyAt(SkPoint surface) const {
  if (!folder_) {
    return false;
  }
  const auto contains = [surface](const toolkit::View& view) {
    return view.boundsInSurface().contains(surface.x(), surface.y());
  };
  return std::none_of(tiles_.begin(), tiles_.end(),
                      [&contains](const auto& each) { return contains(*each.second); }) &&
         std::none_of(fileTiles_.begin(), fileTiles_.end(),
                      [&contains](const auto& each) { return contains(*each.second); }) &&
         !(bar_->visible() && contains(*bar_));
}

}  // namespace veyrune::interface
