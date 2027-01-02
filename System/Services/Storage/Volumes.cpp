// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Volumes.h"

#include <gio/gio.h>

#include <algorithm>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/Handle.h"
#include "Foundation/SignalConnection.h"
#include "Foundation/Text.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/Paths.h"

namespace veyrune::services {
namespace {

constexpr const char* kService = "org.freedesktop.UDisks2";
constexpr const char* kRoot = "/org/freedesktop/UDisks2";
constexpr const char* kBlock = "org.freedesktop.UDisks2.Block";
constexpr const char* kFilesystem = "org.freedesktop.UDisks2.Filesystem";
constexpr const char* kDrive = "org.freedesktop.UDisks2.Drive";
constexpr std::size_t kNameBytes = 128;

foundation::GVariantPtr property(GDBusObjectManager* manager, const char* object,
                                 const char* interface, const char* name) {
  const foundation::GObjectPtr<GDBusInterface> found(
      g_dbus_object_manager_get_interface(manager, object, interface));
  if (!found) {
    return nullptr;
  }
  return foundation::GVariantPtr(g_dbus_proxy_get_cached_property(G_DBUS_PROXY(found.get()), name));
}

bool boolean(const foundation::GVariantPtr& value) {
  return value && g_variant_get_boolean(value.get()) != FALSE;
}

std::string string(const foundation::GVariantPtr& value) {
  return value ? std::string(g_variant_get_string(value.get(), nullptr)) : std::string();
}

// The first mount point of a Filesystem's MountPoints, an array of byte strings.
std::string mountPoint(const foundation::GVariantPtr& value) {
  if (!value || g_variant_n_children(value.get()) == 0) {
    return {};
  }
  const foundation::GVariantPtr first(g_variant_get_child_value(value.get(), 0));
  const char* path = g_variant_get_bytestring(first.get());
  return path ? std::string(path) : std::string();
}

}  // namespace

struct Volumes::Impl {
  explicit Impl(foundation::MainLoop& owner) : loop(owner) {}

  foundation::MainLoop& loop;
  std::vector<Volume> volumes;
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::GObjectPtr<GDBusObjectManager> manager;
  std::vector<foundation::SignalConnection> connections;
  Cancellable cancellable;  // last: cancels before the rest goes

  ~Impl() { connections.clear(); }

  void connect() {
    g_dbus_object_manager_client_new_for_bus(
        G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE, kService, kRoot, nullptr,
        nullptr, nullptr, cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(), [this](GObject*, GAsyncResult* result) {
          GError* error = nullptr;
          manager.reset(g_dbus_object_manager_client_new_for_bus_finish(result, &error));
          if (!manager) {
            g_message("storage: no UDisks2: %s", error->message);
            g_error_free(error);
            settle();
            return;
          }
          connections.emplace_back(manager.get(), "object-added",
                                   G_CALLBACK((onSignal1<Impl, &Impl::update>)), this);
          connections.emplace_back(manager.get(), "object-removed",
                                   G_CALLBACK((onSignal1<Impl, &Impl::update>)), this);
          connections.emplace_back(manager.get(), "interface-proxy-properties-changed",
                                   G_CALLBACK((onSignal4<Impl, &Impl::update>)), this);
          update();
          settle();
        }));
  }

  void update() {
    std::vector<Volume> next;
    GList* objects = g_dbus_object_manager_get_objects(manager.get());
    for (GList* item = objects; item != nullptr; item = item->next) {
      const char* path = g_dbus_object_get_object_path(G_DBUS_OBJECT(item->data));
      GDBusObjectManager* from = manager.get();
      if (!property(from, path, kBlock, "IdType") ||
          !property(from, path, kFilesystem, "MountPoints") ||
          boolean(property(from, path, kBlock, "HintIgnore"))) {
        continue;
      }
      const std::string drive = string(property(from, path, kBlock, "Drive"));
      const bool removable =
          drive.size() > 1 && (boolean(property(from, drive.c_str(), kDrive, "Removable")) ||
                               boolean(property(from, drive.c_str(), kDrive, "MediaRemovable")));
      if (!removable && boolean(property(from, path, kBlock, "HintSystem"))) {
        continue;
      }
      Volume volume;
      volume.object = path;
      const foundation::GVariantPtr size = property(from, path, kBlock, "Size");
      volume.size = size ? g_variant_get_uint64(size.get()) : 0;
      volume.readOnly = boolean(property(from, path, kBlock, "ReadOnly"));
      const std::string media =
          drive.size() > 1 ? string(property(from, drive.c_str(), kDrive, "Media")) : std::string();
      volume.card = media.starts_with("flash");
      std::string label = displayText(string(property(from, path, kBlock, "IdLabel")), kNameBytes);
      if (label.empty()) {
        label = formattedSize(volume.size) + (volume.card ? " memory card" : " drive");
      }
      volume.name = std::move(label);
      const std::string mounted = mountPoint(property(from, path, kFilesystem, "MountPoints"));
      volume.mountUri = mounted.empty() ? std::string() : uriFromPath(mounted);
      next.push_back(std::move(volume));
    }
    g_list_free_full(objects, g_object_unref);
    std::sort(next.begin(), next.end(),
              [](const Volume& a, const Volume& b) { return a.object < b.object; });
    if (next != volumes) {
      volumes = std::move(next);
      changed.emit();
    }
  }

  void call(const std::string& object, const char* method, Reply done) {
    if (!manager) {
      done(foundation::Error{"storage", "Removable storage isn't available."});
      return;
    }
    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    GDBusConnection* bus =
        g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(manager.get()));
    callMethod(bus,
               {kService, object.c_str(), kFilesystem, method, g_variant_new("(a{sv})", &options),
                G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION},
               cancellable.get(), std::move(done));
  }
};

Volumes::Volumes(foundation::MainLoop& loop) : impl_(std::make_unique<Impl>(loop)) {
  impl_->connect();
}

Volumes::~Volumes() = default;

const std::vector<Volume>& Volumes::list() const { return impl_->volumes; }
Signal& Volumes::changed() { return impl_->changed; }
bool Volumes::settled() const { return impl_->settled; }

void Volumes::mount(const std::string& object, Mounted mounted, Completion done) {
  impl_->call(object, "Mount",
              [mounted = std::move(mounted),
               done = std::move(done)](const foundation::Result<foundation::GVariantPtr>& reply) {
                if (!reply) {
                  if (done) {
                    done(reply.error());
                  }
                  return;
                }
                const char* path = nullptr;
                g_variant_get(reply.value().get(), "(&s)", &path);
                if (mounted) {
                  mounted(uriFromPath(path));
                }
                if (done) {
                  done({});
                }
              });
}

void Volumes::unmount(const std::string& object, Completion done) {
  impl_->call(object, "Unmount",
              [done = std::move(done)](const foundation::Result<foundation::GVariantPtr>& reply) {
                if (!done) {
                  return;
                }
                if (reply) {
                  done({});
                } else {
                  done(reply.error());
                }
              });
}

}  // namespace veyrune::services
