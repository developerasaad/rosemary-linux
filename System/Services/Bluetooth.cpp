// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Bluetooth.h"

#include <string>
#include <vector>

#include "Foundation/SignalConnection.h"
#include "Services/Gio.h"

namespace veyrune::services {
namespace {

constexpr const char* kAdapter = "org.bluez.Adapter1";

struct Adapter {
  std::string path;
  bool powered = false;
};

}  // namespace

struct Bluetooth::Impl {
  std::optional<BluetoothState> state;
  std::string adapter;  // the object path of the one in use
  Signal changed;
  foundation::GObjectPtr<GDBusObjectManager> objects;
  std::vector<foundation::SignalConnection> connections;
  Cancellable cancellable;

  std::optional<Adapter> find() const {
    std::optional<Adapter> found;
    GList* list = g_dbus_object_manager_get_objects(objects.get());
    for (GList* item = list; item != nullptr; item = item->next) {
      const foundation::GObjectPtr<GDBusObject> object(static_cast<GDBusObject*>(item->data));
      const foundation::GObjectPtr<GDBusInterface> interface(
          g_dbus_object_get_interface(object.get(), kAdapter));
      const std::string path = g_dbus_object_get_object_path(object.get());
      if (!interface || (found && found->path < path)) {
        continue;
      }
      const foundation::GVariantPtr powered(
          g_dbus_proxy_get_cached_property(G_DBUS_PROXY(interface.get()), "Powered"));
      found =
          Adapter{path, powered && g_variant_is_of_type(powered.get(), G_VARIANT_TYPE_BOOLEAN) &&
                            g_variant_get_boolean(powered.get())};
    }
    g_list_free(list);
    return found;
  }

  void update() {
    std::optional<BluetoothState> next;
    adapter.clear();
    const foundation::GCharPtr service(
        g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(objects.get())));
    if (service) {
      next = BluetoothState{};
      if (const auto found = find()) {
        next = BluetoothState{true, found->powered};
        adapter = found->path;
      }
    }
    if (next != state) {
      state = next;
      changed.emit();
    }
  }

  void watch(const char* signal, GCallback handler) {
    connections.emplace_back(objects.get(), signal, handler, this);
  }

  void start(GObject*, GAsyncResult* result) {
    GError* error = nullptr;
    objects.reset(g_dbus_object_manager_client_new_for_bus_finish(result, &error));
    if (!objects) {
      g_warning("%s", busError("BlueZ", foundation::GErrorPtr(error)).describe().c_str());
      return;
    }
    watch("object-added", G_CALLBACK((onSignal1<Impl, &Impl::update>)));
    watch("object-removed", G_CALLBACK((onSignal1<Impl, &Impl::update>)));
    watch("interface-added", G_CALLBACK((onSignal2<Impl, &Impl::update>)));
    watch("interface-removed", G_CALLBACK((onSignal2<Impl, &Impl::update>)));
    watch("interface-proxy-properties-changed", G_CALLBACK((onSignal4<Impl, &Impl::update>)));
    watch("notify::name-owner", G_CALLBACK((onSignal1<Impl, &Impl::update>)));
    update();
  }

  void setPowered(bool powered, Completion done) {
    if (adapter.empty()) {
      complete(cancellable.get(), std::move(done),
               foundation::Error{"bluetooth", "there is no adapter"});
      return;
    }
    callMethod(
        g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(objects.get())),
        {"org.bluez", adapter.c_str(), "org.freedesktop.DBus.Properties", "Set",
         g_variant_new("(ssv)", kAdapter, "Powered", g_variant_new_boolean(powered))},
        cancellable.get(),
        [this, done = std::move(done)](const foundation::Result<foundation::GVariantPtr>& reply) {
          if (!reply) {
            changed.emit();
          }
          if (done) {
            done(reply ? foundation::Result<void>() : foundation::Result<void>(reply.error()));
          }
        });
  }
};

Bluetooth::Bluetooth() : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  g_dbus_object_manager_client_new_for_bus(
      G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE, "org.bluez", "/", nullptr,
      nullptr, nullptr, impl->cancellable.get(), finishAsync,
      pendingAsync(impl->cancellable.get(),
                   [impl](GObject* source, GAsyncResult* result) { impl->start(source, result); }));
}

Bluetooth::~Bluetooth() = default;

const std::optional<BluetoothState>& Bluetooth::state() const { return impl_->state; }

Signal& Bluetooth::changed() { return impl_->changed; }

void Bluetooth::setPowered(bool powered, Completion done) {
  impl_->setPowered(powered, std::move(done));
}

}  // namespace veyrune::services
