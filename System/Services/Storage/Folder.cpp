// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Folder.h"

#include <gio/gio.h>

#include <chrono>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/Handle.h"
#include "Foundation/SignalConnection.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Places.h"
#include "Services/Storage/Trash.h"

namespace veyrune::services {
namespace {

// Changes that come together are read together.
constexpr auto kSettle = std::chrono::milliseconds(200);

bool operator==(const FolderContents& a, const FolderContents& b) {
  return a.entries == b.entries && a.error == b.error && a.canWrite == b.canWrite &&
         a.windowsNames == b.windowsNames;
}

FolderContents read(Folder::Kind kind, const std::string& uri) {
  switch (kind) {
    case Folder::Kind::Directory:
      return listFolder(uri);
    case Folder::Kind::Trash: {
      FolderContents contents;
      for (const TrashedEntry& trashed : listTrash()) {
        if (std::optional<FileEntry> entry = queryEntry(uriFromPath(trashed.file))) {
          entry->name = shownName(nameOf(trashed.original));
          // Trash may have renamed the file; its kind is its own name's.
          if (const std::string type = typeOfName(nameOf(trashed.original));
              !entry->folder && !entry->link && !type.empty()) {
            entry->mime = type;
            entry->icons = fileIconNames(type);
          }
          entry->original = shownName(trashed.original);
          entry->trashed = trashed.deleted;
          entry->hidden = false;
          contents.entries.push_back(std::move(*entry));
        }
      }
      contents.canWrite = false;
      return contents;
    }
    case Folder::Kind::Recent:
      return {.entries = recentFiles(), .error = {}, .canWrite = false};
  }
  return {};
}

}  // namespace

struct Folder::Impl {
  Impl(foundation::MainLoop& owner, Kind type, std::string where)
      : loop(owner), kind(type), uri(std::move(where)) {}

  foundation::MainLoop& loop;
  const Kind kind;
  const std::string uri;
  std::optional<FolderContents> contents;
  Signal changed;
  std::vector<foundation::GObjectPtr<GFileMonitor>> monitors;
  std::vector<foundation::SignalConnection> connections;
  foundation::Source pending;
  bool reading = false;
  bool stale = false;
  Cancellable cancellable;  // last: cancels before the rest goes

  ~Impl() {
    connections.clear();
    for (const auto& monitor : monitors) {
      g_file_monitor_cancel(monitor.get());
    }
  }

  void watch(const std::string& path, bool isFolder) {
    const foundation::GObjectPtr<GFile> file(g_file_new_for_path(path.c_str()));
    foundation::GObjectPtr<GFileMonitor> monitor(
        isFolder
            ? g_file_monitor_directory(file.get(), G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr)
            : g_file_monitor_file(file.get(), G_FILE_MONITOR_NONE, nullptr, nullptr));
    if (!monitor) {
      return;
    }
    connections.emplace_back(monitor.get(), "changed", G_CALLBACK(&Impl::touched), this);
    monitors.push_back(std::move(monitor));
  }

  static void touched(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer data) {
    static_cast<Impl*>(data)->schedule();
  }

  void schedule() {
    if (!pending) {
      pending = loop.after(kSettle, [this] {
        pending.reset();
        load();
      });
    }
  }

  void load() {
    if (reading) {
      stale = true;
      return;
    }
    reading = true;
    runInThread<FolderContents>(
        cancellable.get(), [kind = kind, uri = uri] { return read(kind, uri); },
        [this](FolderContents& next) {
          reading = false;
          if (!contents || !(*contents == next)) {
            contents = std::move(next);
            changed.emit();
          }
          if (std::exchange(stale, false)) {
            load();
          }
        });
  }
};

Folder::Folder(foundation::MainLoop& loop, Kind kind, std::string uri)
    : impl_(std::make_unique<Impl>(loop, kind, std::move(uri))) {
  Impl* impl = impl_.get();
  switch (kind) {
    case Kind::Directory:
      if (const std::optional<std::string> path = pathFromUri(impl->uri)) {
        impl->watch(*path, true);
      }
      break;
    case Kind::Trash:
      // The home trash exists once anything was trashed; watch it either way.
      impl->watch(join(g_get_user_data_dir(), "Trash/files"), true);
      for (const std::string& trash : trashFolders()) {
        impl->watch(join(trash, "files"), true);
      }
      break;
    case Kind::Recent:
      impl->watch(recentRecord(), false);
      break;
  }
  impl->load();
}

Folder::~Folder() = default;

Folder::Kind Folder::kind() const { return impl_->kind; }
const std::string& Folder::uri() const { return impl_->uri; }
const std::optional<FolderContents>& Folder::contents() const { return impl_->contents; }
Signal& Folder::changed() { return impl_->changed; }
void Folder::reload() { impl_->load(); }

}  // namespace veyrune::services
