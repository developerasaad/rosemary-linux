// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Screens/PlacesScreen.h"

#include <glib.h>
#include <sys/statvfs.h>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "Applications/Files/Files.h"
#include "Interface/Components/Button.h"
#include "Interface/Components/GroupedList.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/Places.h"

namespace veyrune::files {
namespace {

constexpr float kHeaderHeight = 56;
constexpr float kRowHeight = 60;
constexpr float kIcon = 40;

// What the transfers row says; empty without one.
std::string transfersNote(const std::vector<services::OperationInfo>& operations) {
  const auto active =
      std::count_if(operations.begin(), operations.end(), [](const services::OperationInfo& each) {
        return services::isTransfer(each.type) && !services::isFinished(each.state);
      });
  if (active > 0) {
    return std::to_string(active) + " under way";
  }
  const bool failed =
      std::any_of(operations.begin(), operations.end(), [](const services::OperationInfo& each) {
        return each.state == services::OperationState::Failed;
      });
  return failed ? "Something failed" : "";
}

}  // namespace

PlacesScreen::PlacesScreen(FilesApp& app)
    : app_(app), trash_(app.environment().loop, services::Folder::Kind::Trash) {
  trashChanged_ = trash_.changed().connect([this] { refresh(); });
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  header_ = &column_->emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 8.0F,
                                               toolkit::Insets::symmetric(20, 6));
  header_->setPreferredSize({0, kHeaderHeight});
  scroll_ = &column_->emplace<toolkit::ScrollView>();
  scroll_->setFlex(1);
  volumes_ = app_.environment().volumes.changed().connect([this] { refresh(); });
  // Progress alone changes nothing here, so that the list stays as it is.
  operations_ = app_.environment().operations.changed().connect([this] {
    if (transfersNote(app_.environment().operations.list()) != transfers_) {
      refresh();
    }
  });
  measureSpace();
  refresh();
}

void PlacesScreen::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
}

void PlacesScreen::appearanceChanged() { refresh(); }

void PlacesScreen::measureSpace() {
  services::runInThread<std::string>(
      cancellable_.get(),
      [home = std::string(g_get_home_dir())] {
        struct statvfs space{};
        if (statvfs(home.c_str(), &space) != 0) {
          return std::string();
        }
        const auto block = static_cast<std::uint64_t>(space.f_frsize);
        return services::formattedSize(static_cast<std::uint64_t>(space.f_bavail) * block) +
               " free of " +
               services::formattedSize(static_cast<std::uint64_t>(space.f_blocks) * block);
      },
      [this](std::string& text) {
        space_ = text;
        refresh();
      });
}

toolkit::ListRow& PlacesScreen::row(toolkit::Linear& group, const std::string& title,
                                    const std::string& subtitle, const std::string& icon) {
  auto& added = group.emplace<toolkit::ListRow>(title);
  added.setPreferredSize({0, kRowHeight});
  added.setSubtitle(subtitle);
  added.setTile(nullptr);
  icons_[title] = &added;
  app_.environment().images.file(
      slots_[title], {icon}, kIcon, appearance().dark, [this, title](sk_sp<SkImage> image) {
        if (const auto found = icons_.find(title); found != icons_.end()) {
          found->second->setTile(std::move(image));
        }
      });
  return added;
}

void PlacesScreen::refresh() {
  const bool picking = app_.picking().has_value();
  header_->clearChildren();
  auto& title = header_->emplace<toolkit::Label>(
      !picking                                                ? "Files"
      : app_.picking()->type == services::OperationType::Move ? "Move to"
                                                              : "Copy to",
      toolkit::TextRole::Title);
  title.setFlex(1);
  title.setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  if (picking) {
    auto& cancel = header_->emplace<toolkit::Button>("Cancel", toolkit::ButtonStyle::Plain);
    cancel.setAlign(toolkit::Align::End, toolkit::Align::Center);
    cancel.setOnClick([this] { app_.cancelPick(); });
  }

  transfers_ = transfersNote(app_.environment().operations.list());
  icons_.clear();
  auto& content = scroll_->setContent(std::make_unique<toolkit::Linear>(
      toolkit::Axis::Vertical, 12.0F, toolkit::Insets{16, 4, 16, 32}));
  auto& places = content.emplace<toolkit::GroupedList>(true);
  for (const services::Place& place : services::userPlaces()) {
    row(places, place.name, {}, place.icon).setOnClick([this, uri = place.uri] {
      app_.showFolder(uri);
    });
  }

  if (!picking) {
    auto& used = content.emplace<toolkit::GroupedList>(true);
    row(used, "Recent", {}, "folder-recent").setOnClick([this] { app_.showRecent(); });
    const bool full = trash_.contents() && !trash_.contents()->entries.empty();
    row(used, "Trash", {}, full ? "user-trash-full" : "user-trash").setOnClick([this] {
      app_.showTrash();
    });
    if (!transfers_.empty()) {
      row(used, "Transfers", transfers_, "folder-downloads").setOnClick([this] {
        app_.showTransfers();
      });
    }
  }

  auto& storage = content.emplace<toolkit::GroupedList>(true);
  row(storage, "Internal storage", space_, "drive-harddisk").setOnClick([this] {
    app_.showFolder("file:///");
  });
  for (const services::Volume& volume : app_.environment().volumes.list()) {
    const bool mounted = !volume.mountUri.empty();
    const std::string detail = mounted ? services::formattedSize(volume.size) +
                                             (volume.readOnly ? " \u00B7 Read-only" : "")
                                       : std::string("Not mounted");
    toolkit::Linear* group = &storage;
    if (mounted) {
      group = &storage.emplace<toolkit::Linear>(toolkit::Axis::Horizontal);
    }
    auto& added =
        row(*group, volume.name, detail, volume.card ? "media-flash" : "drive-removable-media");
    added.setFlex(mounted ? 1.0F : 0.0F);
    added.setOnClick([this, volume] {
      if (!volume.mountUri.empty()) {
        app_.showFolder(volume.mountUri);
        return;
      }
      app_.environment().volumes.mount(
          volume.object,
          [this, alive = std::weak_ptr<const bool>(alive_)](const std::string& uri) {
            if (!alive.expired()) {
              app_.showFolder(uri);
            }
          },
          [message = app_.environment().message](const foundation::Result<void>& result) {
            if (!result) {
              message("Could not open the storage: " + result.error().message);
            }
          });
    });
    if (mounted) {
      auto& eject = group->emplace<toolkit::Button>("Eject", toolkit::ButtonStyle::Plain);
      eject.setAlign(toolkit::Align::End, toolkit::Align::Center);
      eject.setOnClick([this, object = volume.object] {
        app_.environment().volumes.unmount(object, [message = app_.environment().message](
                                                       const foundation::Result<void>& result) {
          message(result ? "It can be removed now" : "Could not eject: " + result.error().message);
        });
      });
    }
  }
  requestLayout();
}

}  // namespace veyrune::files
