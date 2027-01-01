// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/FileOperations.h"

#include <gio/gio.h>

#include <algorithm>
#include <map>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/Handle.h"
#include "Services/Storage/Wire.h"

namespace veyrune::services {

struct FileOperations::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  foundation::MainLoop& loop;
  std::vector<OperationInfo> operations;
  Signal changed;
  foundation::GObjectPtr<GDBusConnection> bus;
  guint signal = 0;
  std::unique_ptr<NameWatch> watch;
  bool listing = false;
  bool stale = false;
  // Waiting for the end of operations started here, by id.
  std::map<std::uint64_t, Finished> waiting;
  Cancellable cancellable;  // last: cancels before the rest goes

  ~Impl() {
    watch.reset();
    if (signal != 0) {
      g_dbus_connection_signal_unsubscribe(bus.get(), signal);
    }
  }

  void fetch() {
    if (!bus) {
      return;
    }
    if (listing) {
      stale = true;
      return;
    }
    listing = true;
    callMethod(bus.get(), {wire::kName, wire::kPath, wire::kInterface, "List"}, cancellable.get(),
               [this](const foundation::Result<foundation::GVariantPtr>& reply) {
                 listing = false;
                 if (reply) {
                   apply(reply.value().get());
                 }
                 if (std::exchange(stale, false)) {
                   fetch();
                 }
               });
  }

  void apply(GVariant* reply) {
    const foundation::GVariantPtr all(g_variant_get_child_value(reply, 0));
    std::vector<OperationInfo> next;
    GVariantIter items;
    g_variant_iter_init(&items, all.get());
    while (const foundation::GVariantPtr item{g_variant_iter_next_value(&items)}) {
      if (std::optional<OperationInfo> operation = wire::unpack(item.get())) {
        next.push_back(std::move(*operation));
      }
    }
    if (next != operations) {
      operations = std::move(next);
      changed.emit();
    }
    settle();
  }

  // Tells those waiting for operations that have ended.
  void settle() {
    std::vector<std::pair<Finished, OperationInfo>> done;
    for (auto it = waiting.begin(); it != waiting.end();) {
      const auto found =
          std::find_if(operations.begin(), operations.end(),
                       [&it](const OperationInfo& each) { return each.id == it->first; });
      if (found != operations.end() && isFinished(found->state)) {
        done.emplace_back(std::move(it->second), *found);
        it = waiting.erase(it);
      } else {
        ++it;
      }
    }
    for (const auto& [finished, operation] : done) {
      finished(operation);
    }
  }

  void request(const char* method, GVariant* parameters, Reply done) {
    if (!bus) {
      g_variant_unref(g_variant_ref_sink(parameters));
      if (done) {
        done(foundation::Error{"files", "The file service is unavailable."});
      }
      return;
    }
    callMethod(bus.get(), {wire::kName, wire::kPath, wire::kInterface, method, parameters},
               cancellable.get(), std::move(done));
  }
};

FileOperations::FileOperations(foundation::MainLoop& loop, bool start)
    : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  GError* error = nullptr;
  impl->bus.reset(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error));
  if (!impl->bus) {
    g_warning("files: no session bus: %s", error->message);
    g_error_free(error);
    return;
  }
  impl->signal = g_dbus_connection_signal_subscribe(
      impl->bus.get(), wire::kName, wire::kInterface, "Changed", wire::kPath, nullptr,
      G_DBUS_SIGNAL_FLAGS_NONE,
      [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*,
         gpointer self) { static_cast<Impl*>(self)->fetch(); },
      impl, nullptr);
  impl->watch = std::make_unique<NameWatch>(
      G_BUS_TYPE_SESSION, wire::kName, [impl](GDBusConnection*) { impl->fetch(); },
      [impl] {
        if (!impl->operations.empty()) {
          impl->operations.clear();
          impl->changed.emit();
        }
      },
      start ? G_BUS_NAME_WATCHER_FLAGS_AUTO_START : G_BUS_NAME_WATCHER_FLAGS_NONE);
}

FileOperations::~FileOperations() = default;

void FileOperations::activate() {
  if (!impl_->bus) {
    return;
  }
  g_dbus_connection_call(impl_->bus.get(), "org.freedesktop.DBus", "/org/freedesktop/DBus",
                         "org.freedesktop.DBus", "StartServiceByName",
                         g_variant_new("(su)", wire::kName, 0U), nullptr, G_DBUS_CALL_FLAGS_NONE,
                         -1, nullptr, nullptr, nullptr);
}

const std::vector<OperationInfo>& FileOperations::list() const { return impl_->operations; }

const OperationInfo* FileOperations::find(std::uint64_t id) const {
  const auto found = std::find_if(impl_->operations.begin(), impl_->operations.end(),
                                  [id](const OperationInfo& each) { return each.id == id; });
  return found == impl_->operations.end() ? nullptr : &*found;
}

Signal& FileOperations::changed() { return impl_->changed; }

void FileOperations::start(OperationRequest request, Started done) {
  impl_->request("Start", wire::packRequest(request),
                 [impl = impl_.get(), done = std::move(done)](
                     const foundation::Result<foundation::GVariantPtr>& reply) {
                   if (!reply) {
                     if (done) {
                       done(reply.error());
                     }
                     return;
                   }
                   guint64 id = 0;
                   g_variant_get(reply.value().get(), "(t)", &id);
                   if (done) {
                     done(static_cast<std::uint64_t>(id));
                   }
                   impl->fetch();
                 });
}

void FileOperations::run(OperationRequest request, Completion refused, Finished finished) {
  start(std::move(request),
        [impl = impl_.get(), refused = std::move(refused),
         finished = std::move(finished)](const foundation::Result<std::uint64_t>& id) {
          if (!id) {
            if (refused) {
              refused(id.error());
            }
            return;
          }
          if (finished) {
            impl->waiting[id.value()] = finished;
            impl->settle();
          }
        });
}

void FileOperations::act(std::uint64_t id, OperationAction action) {
  impl_->request(
      "Act", g_variant_new("(ts)", static_cast<guint64>(id), std::string(toString(action)).c_str()),
      {});
}

void FileOperations::actAll(OperationAction action) {
  impl_->request("ActAll", g_variant_new("(s)", std::string(toString(action)).c_str()), {});
}

void FileOperations::resolve(std::uint64_t id, std::uint32_t serial, ConflictChoice choice,
                             bool all) {
  impl_->request("Resolve",
                 g_variant_new("(tusb)", static_cast<guint64>(id), serial,
                               std::string(toString(choice)).c_str(), static_cast<gboolean>(all)),
                 {});
}

}  // namespace veyrune::services
