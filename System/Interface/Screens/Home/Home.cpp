// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Screens/Home/Home.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

#include "Interface/Components/ContextArea.h"
#include "Interface/Components/Icon.h"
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
constexpr float kEmblem = 18;
constexpr const char* kTrash = "trash:";
constexpr float kPendingCut = 0.45F;
constexpr float kSelectionAlpha = 0.25F;
constexpr float kSelectionRadius = 16;

std::unique_ptr<toolkit::Grid> screenGrid() {
  return std::make_unique<toolkit::Grid>(Home::kColumns, Home::kRowHeight, 0.0F,
                                         toolkit::Insets::all(kPadding));
}

}  // namespace

// A file on home: a tile that also shows that it is selected, and that it is a
// link.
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
    toolkit::Button::paint(canvas, appearance);
    const SkRect icon = iconArea(appearance);
    toolkit::drawImage(
        canvas, emblem_,
        SkRect::MakeXYWH(icon.left() - 2, icon.bottom() - kEmblem + 2, kEmblem, kEmblem));
  }

 private:
  bool selected_ = false;
  sk_sp<SkImage> emblem_;
};

// Holds the carousel, the dots and the selection bar, which home places.
class Home::Page final : public toolkit::View {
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
  carousel_ = &page.emplace<toolkit::Carousel>();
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
  area_->arrange(localBounds(), appearance);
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
    if (entry.destination == kTrash) {
      button.setOnLongPress([this, id = entry.id](SkPoint point) { trashMenu(id, point); });
    }
    // Its last image until the one asked for arrives, so that nothing blinks.
    if (const auto known = images_.find(entry.id); known != images_.end()) {
      button.setIcon(known->second);
    }
    button.setIconShown(!hidden(entry));
    tiles_[entry.id] = &button;
    context_.images.application(icons_[entry.id], entry.icon, appearance().metrics.iconApplication,
                                appearance().dark, [this, id = entry.id](sk_sp<SkImage> image) {
                                  if (const auto found = tiles_.find(id); found != tiles_.end()) {
                                    found->second->setIcon(image);
                                    if (images_[id] != image) {
                                      images_[id] = std::move(image);
                                      changed();
                                    }
                                  }
                                });
  }
  bool linked = false;
  for (std::size_t i = 0; i < fileEntries_.size(); ++i) {
    const services::FileEntry& entry = fileEntries_[i];
    FileTile& tile = cell(entries_.size() + i).emplace<FileTile>(entry.name);
    tile.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    tile.setOnClick([this, uri = entry.uri] { tapFile(uri); });
    tile.setOnLongPress([this, uri = entry.uri](SkPoint point) { holdFile(uri, point); });
    if (const auto known = images_.find(entry.uri); known != images_.end()) {
      tile.setIcon(known->second);
    }
    if (entry.link) {
      tile.setEmblem(link_);
      linked = true;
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

services::ActionContext Home::actionContext(std::vector<services::FileEntry> items) const {
  const bool writable = folder_ && folder_->contents() && folder_->contents()->canWrite;
  const bool clipboard =
      files_.clipboard && files_.clipboard() && !files_.clipboard()->uris.empty();
  return {.location = services::Location::Home,
          .items = std::move(items),
          .writable = writable,
          .clipboard = clipboard,
          .listed = !fileEntries_.empty()};
}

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
  const services::ActionContext chosen = actionContext(selectedEntries());
  cut_->setVisible(services::applies(services::FileAction::Cut, chosen));
  copy_->setVisible(services::applies(services::FileAction::Copy, chosen));
  const bool trashable = services::applies(services::FileAction::Trash, chosen);
  remove_->setTitle(trashable ? "Trash" : "Delete");
  remove_->setVisible(trashable || services::applies(services::FileAction::Delete, chosen));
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

void Home::holdFile(const std::string& uri, SkPoint point) {
  if (!selecting_) {
    fileMenu(uri, point);
  } else if (chosen_.contains(uri)) {
    selectionMenu(uri, point);
  } else {
    // Marked first, so that a menu never acts on more than it shows.
    tapFile(uri);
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
  FileMenu menu(actionContext({entry}));
  menu.add(Action::Open, [this, entry] { files_.commands->open(entry); });
  menu.add(Action::OpenWith, files_.commands->openWithItems(entry));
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
  menu.add(Action::Rename, [this, entry] { files_.commands->rename(entry); });
  menu.separator();
  menu.add(Action::Trash, [this, entry] { trash({entry}, false); });
  menu.add(Action::Delete, [this, entry] { trash({entry}, true); });
  menu.separator();
  menu.add(Action::Properties, [this, uri] { files_.show("properties:" + uri); });
  menu.item({.label = "Show in Files", .icon = "action/reveal-in-folder", .activate = [this] {
               files_.show(folder_->uri());
             }});
  show(menu.take(), fileAnchor(uri), point, "file " + uri);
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
  menu.add(Action::Cut, [this, uris] {
    back();
    files_.setClipboard({.cut = true, .uris = uris});
  });
  menu.add(Action::Copy, [this, uris] {
    back();
    files_.setClipboard({.cut = false, .uris = uris});
  });
  menu.add(Action::Duplicate, [this, uris] {
    back();
    files_.commands->duplicate(uris);
  });
  menu.add(Action::Rename, [this, first] {
    back();
    files_.commands->rename(first);
  });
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
  menu.add(Action::NewFolder, [this, folder] { files_.commands->create(folder, true); });
  menu.add(Action::NewFile, [this, folder] { files_.commands->create(folder, false); });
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
