// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Screens/PropertiesScreen.h"

#include <gio/gio.h>
#include <glib.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdint>
#include <optional>
#include <utility>

#include "Applications/Files/Files.h"
#include "Foundation/Handle.h"
#include "Interface/Components/GroupedList.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Tree.h"

namespace veyrune::files {
namespace {

std::string moment(std::int64_t seconds) {
  const foundation::Handle<GDateTime, g_date_time_unref> when(
      g_date_time_new_from_unix_local(seconds));
  if (!when) {
    return "Unknown";
  }
  const foundation::GCharPtr text(g_date_time_format(when.get(), "%-e %b %Y, %H:%M"));
  return text ? std::string(text.get()) : std::string("Unknown");
}

// Such as "rwxr-x---".
std::string permissions(std::uint32_t mode) {
  std::string text;
  const std::uint32_t bits[] = {S_IRUSR, S_IWUSR, S_IXUSR, S_IRGRP, S_IWGRP,
                                S_IXGRP, S_IROTH, S_IWOTH, S_IXOTH};
  const char letters[] = "rwxrwxrwx";
  for (std::size_t i = 0; i < 9; ++i) {
    text += (mode & bits[i]) != 0 ? letters[i] : '-';
  }
  return text;
}

std::string kindOf(const services::FileDetails& details) {
  if (details.entry.link) {
    return "Link";
  }
  if (details.entry.folder) {
    return "Folder";
  }
  const foundation::GCharPtr text(g_content_type_get_description(details.entry.mime.c_str()));
  return text ? std::string(text.get()) : details.entry.mime;
}

// "12 items, 3.4 MB", counting everything below a folder, hidden or not.
std::string counted(const std::string& path) {
  services::TransferControl none;
  std::vector<services::TreeEntry> entries;
  std::vector<std::string> unreadable;
  services::walkTree(path, none, entries, unreadable);
  std::uint64_t bytes = 0;
  std::size_t items = 0;
  for (const services::TreeEntry& entry : entries) {
    bytes += entry.size;
    items += entry.relative.empty() ? 0U : 1U;
  }
  std::string text = std::to_string(items) + (items == 1 ? " item, " : " items, ") +
                     services::formattedSize(bytes);
  if (!unreadable.empty()) {
    text += " (some folders can't be read)";
  }
  return text;
}

}  // namespace

PropertiesScreen::PropertiesScreen(FilesApp& app, const std::string& uri) : app_(app) {
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  column_->emplace<toolkit::ScreenHeader>("Properties", [this] { app_.pop(); });
  auto& scroll = column_->emplace<toolkit::ScrollView>();
  scroll.setFlex(1);
  content_ = &scroll.setContent(std::make_unique<toolkit::Linear>(toolkit::Axis::Vertical, 12.0F,
                                                                  toolkit::Insets{16, 4, 16, 32}));
  services::runInThread<std::optional<services::FileDetails>>(
      cancellable_.get(), [uri] { return services::queryDetails(uri); },
      [this](std::optional<services::FileDetails>& details) {
        if (details) {
          show(*details);
        } else {
          content_->emplace<toolkit::Label>("It no longer exists.", toolkit::TextRole::Label,
                                            toolkit::ColorRole::TextSecondary);
        }
      });
}

void PropertiesScreen::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
}

toolkit::ListRow& PropertiesScreen::field(toolkit::GroupedList& group, const std::string& name,
                                          const std::string& value) {
  auto& row = group.emplace<toolkit::ListRow>(name);
  row.setSubtitle(value);
  row.setPreferredSize({0, 56});
  return row;
}

void PropertiesScreen::show(const services::FileDetails& details) {
  auto& general = content_->emplace<toolkit::GroupedList>(true);
  field(general, "Name", details.entry.name);
  field(general, "Location", services::parentOf(details.path));
  field(general, "Type", kindOf(details));
  size_ = &field(general, details.entry.folder ? "Contents" : "Size",
                 details.entry.folder && !details.entry.link
                     ? std::string("Counting\u2026")
                     : services::formattedSize(details.entry.size));
  if (!details.linkTarget.empty()) {
    field(general, "Points to", details.linkTarget);
  }
  auto& times = content_->emplace<toolkit::GroupedList>(true);
  field(times, "Modified", moment(details.entry.modified));
  field(times, "Accessed", moment(details.accessed));
  auto& access = content_->emplace<toolkit::GroupedList>(true);
  field(access, "Owner", details.owner);
  field(access, "Group", details.group);
  field(access, "Permissions", permissions(details.mode));
  auto& storage = content_->emplace<toolkit::GroupedList>(true);
  field(storage, "Free space",
        services::formattedSize(details.freeBytes) + " of " +
            services::formattedSize(details.totalBytes) +
            (details.readOnlyStorage ? " \u00B7 Read-only" : ""));
  requestLayout();
  if (details.entry.folder && !details.entry.link) {
    const std::optional<std::string> path = services::pathFromUri(details.entry.uri);
    if (path) {
      services::runInThread<std::string>(
          cancellable_.get(), [path = *path] { return counted(path); },
          [this](std::string& text) { size_->setSubtitle(text); });
    }
  }
}

}  // namespace veyrune::files
