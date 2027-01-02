// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Network/Bluetooth.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"
#include "Foundation/Text.h"

namespace veyrune::services {
namespace {

constexpr const char* kAdapter = "org.bluez.Adapter1";
constexpr const char* kDevice = "org.bluez.Device1";
constexpr const char* kAgentPath = "/org/veyrune/bluetooth/agent";

constexpr const char* kAgentInterface = R"(
<node>
  <interface name="org.bluez.Agent1">
    <method name="Release"/>
    <method name="RequestPinCode">
      <arg type="o" direction="in"/><arg type="s" direction="out"/>
    </method>
    <method name="DisplayPinCode">
      <arg type="o" direction="in"/><arg type="s" direction="in"/>
    </method>
    <method name="RequestPasskey">
      <arg type="o" direction="in"/><arg type="u" direction="out"/>
    </method>
    <method name="DisplayPasskey">
      <arg type="o" direction="in"/><arg type="u" direction="in"/><arg type="q" direction="in"/>
    </method>
    <method name="RequestConfirmation">
      <arg type="o" direction="in"/><arg type="u" direction="in"/>
    </method>
    <method name="RequestAuthorization">
      <arg type="o" direction="in"/>
    </method>
    <method name="AuthorizeService">
      <arg type="o" direction="in"/><arg type="s" direction="in"/>
    </method>
    <method name="Cancel"/>
  </interface>
</node>
)";

bool boolProperty(GDBusProxy* proxy, const char* name) {
  const foundation::GVariantPtr value(g_dbus_proxy_get_cached_property(proxy, name));
  return value && g_variant_is_of_type(value.get(), G_VARIANT_TYPE_BOOLEAN) &&
         g_variant_get_boolean(value.get());
}

std::string stringProperty(GDBusProxy* proxy, const char* name) {
  const foundation::GVariantPtr value(g_dbus_proxy_get_cached_property(proxy, name));
  if (!value || !g_variant_is_of_type(value.get(), G_VARIANT_TYPE_STRING)) {
    return {};
  }
  return g_variant_get_string(value.get(), nullptr);
}

}  // namespace

struct Bluetooth::Impl {
  Role role = Role::System;
  std::optional<BluetoothState> state;
  std::string adapter;  // the object path of the one in use
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::GObjectPtr<GDBusObjectManager> objects;
  std::vector<foundation::SignalConnection> connections;
  std::optional<PairingRequest> pairing;
  GDBusMethodInvocation* invocation = nullptr;  // of the pairing request
  std::uint64_t lastRequest = 0;
  std::optional<bool> requestedPower;
  std::uint64_t powerRequest = 0;  // the latest, whose answer ends the wait
  GDBusNodeInfo* agentInfo = nullptr;
  guint agentObject = 0;
  Cancellable cancellable;

  ~Impl() {
    answer(false);
    if (agentObject != 0 && objects) {
      g_dbus_connection_unregister_object(bus(), agentObject);
    }
    if (agentInfo) {
      g_dbus_node_info_unref(agentInfo);
    }
  }

  GDBusConnection* bus() const {
    return g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(objects.get()));
  }

  BluetoothState read() {
    BluetoothState next;
    adapter.clear();
    std::vector<std::pair<std::string, BluetoothDevice>> devices;
    GList* list = g_dbus_object_manager_get_objects(objects.get());
    for (GList* item = list; item != nullptr; item = item->next) {
      const foundation::GObjectPtr<GDBusObject> object(static_cast<GDBusObject*>(item->data));
      const std::string path = g_dbus_object_get_object_path(object.get());
      const foundation::GObjectPtr<GDBusInterface> radio(
          g_dbus_object_get_interface(object.get(), kAdapter));
      if (radio && (adapter.empty() || path < adapter)) {
        adapter = path;
        next.adapter = true;
        next.powered = boolProperty(G_DBUS_PROXY(radio.get()), "Powered");
        next.discovering = boolProperty(G_DBUS_PROXY(radio.get()), "Discovering");
      }
      const foundation::GObjectPtr<GDBusInterface> device(
          g_dbus_object_get_interface(object.get(), kDevice));
      if (device) {
        GDBusProxy* proxy = G_DBUS_PROXY(device.get());
        BluetoothDevice entry;
        entry.path = path;
        entry.name = displayText(stringProperty(proxy, "Alias"), 128);
        entry.address = stringProperty(proxy, "Address");
        entry.kind = stringProperty(proxy, "Icon");
        entry.paired = boolProperty(proxy, "Paired");
        entry.connected = boolProperty(proxy, "Connected");
        devices.emplace_back(stringProperty(proxy, "Name"), std::move(entry));
      }
    }
    g_list_free(list);
    for (auto& [name, device] : devices) {
      // A device without a name is of no use to choose while unpaired.
      if (device.paired || !name.empty()) {
        next.devices.push_back(std::move(device));
      }
    }
    std::sort(next.devices.begin(), next.devices.end(),
              [](const BluetoothDevice& a, const BluetoothDevice& b) {
                return a.paired != b.paired ? a.paired : a.name < b.name;
              });
    next.pairing = pairing;
    next.requestedPower = requestedPower;
    return next;
  }

  void update() {
    std::optional<BluetoothState> next;
    const foundation::GCharPtr service(
        g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(objects.get())));
    if (service) {
      next = read();
    } else {
      answer(false);
      adapter.clear();
      requestedPower.reset();
    }
    if (next != state) {
      state = std::move(next);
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
      settle();
      return;
    }
    watch("object-added", G_CALLBACK((onSignal1<Impl, &Impl::update>)));
    watch("object-removed", G_CALLBACK((onSignal1<Impl, &Impl::update>)));
    watch("interface-added", G_CALLBACK((onSignal2<Impl, &Impl::update>)));
    watch("interface-removed", G_CALLBACK((onSignal2<Impl, &Impl::update>)));
    watch("interface-proxy-properties-changed", G_CALLBACK((onSignal4<Impl, &Impl::update>)));
    watch("notify::name-owner", G_CALLBACK((onSignal1<Impl, &Impl::restarted>)));
    if (role == Role::System) {
      registerAgent();
    }
    update();
    settle();
  }

  void restarted() {
    update();
    if (state) {
      announceAgent();
    }
  }

  void registerAgent() {
    agentInfo = g_dbus_node_info_new_for_xml(kAgentInterface, nullptr);
    static const GDBusInterfaceVTable table = {
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
           GVariant* parameters, GDBusMethodInvocation* call,
           gpointer self) { static_cast<Impl*>(self)->agentCall(method, parameters, call); },
        nullptr,
        nullptr,
        {}};
    if (agentInfo) {
      agentObject = g_dbus_connection_register_object(bus(), kAgentPath, agentInfo->interfaces[0],
                                                      &table, this, nullptr, nullptr);
    }
    announceAgent();
  }

  void announceAgent() {
    if (agentObject == 0) {
      return;
    }
    callMethod(bus(),
               {"org.bluez", "/org/bluez", "org.bluez.AgentManager1", "RegisterAgent",
                g_variant_new("(os)", kAgentPath, "DisplayYesNo")},
               cancellable.get(), [this](const foundation::Result<foundation::GVariantPtr>& reply) {
                 if (reply) {
                   callMethod(bus(),
                              {"org.bluez", "/org/bluez", "org.bluez.AgentManager1",
                               "RequestDefaultAgent", g_variant_new("(o)", kAgentPath)},
                              cancellable.get(), [](const auto&) {});
                 }
               });
  }

  std::string nameOf(const char* path) const {
    if (state) {
      for (const BluetoothDevice& device : state->devices) {
        if (device.path == path) {
          return device.name;
        }
      }
    }
    return "Device";
  }

  void ask(const char* path, std::string passkey, GDBusMethodInvocation* call) {
    answer(false);
    pairing = PairingRequest{++lastRequest, nameOf(path), std::move(passkey)};
    invocation = call;
    update();
  }

  void answer(bool accepted) {
    if (invocation) {
      if (accepted) {
        g_dbus_method_invocation_return_value(invocation, nullptr);
      } else {
        g_dbus_method_invocation_return_dbus_error(invocation, "org.bluez.Error.Rejected",
                                                   "rejected");
      }
      invocation = nullptr;
    }
    pairing.reset();
  }

  void agentCall(const std::string& method, GVariant* parameters, GDBusMethodInvocation* call) {
    const char* path = "";
    if (method == "RequestConfirmation") {
      guint32 passkey = 0;
      g_variant_get(parameters, "(&ou)", &path, &passkey);
      char text[8];
      std::snprintf(text, sizeof(text), "%06u", passkey);
      ask(path, text, call);
    } else if (method == "RequestAuthorization") {
      g_variant_get(parameters, "(&o)", &path);
      ask(path, {}, call);
    } else if (method == "AuthorizeService") {
      // Only for devices that are paired already.
      g_dbus_method_invocation_return_value(call, nullptr);
    } else if (method == "Cancel") {
      answer(false);
      g_dbus_method_invocation_return_value(call, nullptr);
      update();
    } else if (method == "Release" || method == "DisplayPinCode" || method == "DisplayPasskey") {
      g_dbus_method_invocation_return_value(call, nullptr);
    } else {
      // Entering codes on this side is not supported.
      g_dbus_method_invocation_return_dbus_error(call, "org.bluez.Error.Rejected", "rejected");
    }
  }

  void call(const std::string& path, const char* interface, const char* method,
            GVariant* parameters, Completion done) {
    if (!state || path.empty()) {
      if (parameters) {
        g_variant_unref(g_variant_ref_sink(parameters));
      }
      complete(cancellable.get(), std::move(done),
               foundation::Error{"bluetooth", "there is no adapter"});
      return;
    }
    callMethod(
        bus(), {"org.bluez", path.c_str(), interface, method, parameters}, cancellable.get(),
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

Bluetooth::Bluetooth(Role role) : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  impl->role = role;
  g_dbus_object_manager_client_new_for_bus(
      G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE, "org.bluez", "/", nullptr,
      nullptr, nullptr, impl->cancellable.get(), finishAsync,
      pendingAsync(impl->cancellable.get(),
                   [impl](GObject* source, GAsyncResult* result) { impl->start(source, result); }));
}

Bluetooth::~Bluetooth() = default;

const std::optional<BluetoothState>& Bluetooth::state() const { return impl_->state; }
Signal& Bluetooth::changed() { return impl_->changed; }
bool Bluetooth::settled() const { return impl_->settled; }

void Bluetooth::setPowered(bool powered, Completion done) {
  Impl* impl = impl_.get();
  const std::uint64_t request = ++impl->powerRequest;
  if (impl->state && !impl->adapter.empty()) {
    impl->requestedPower = powered;
    impl->update();
  }
  impl->call(impl->adapter, "org.freedesktop.DBus.Properties", "Set",
             g_variant_new("(ssv)", kAdapter, "Powered", g_variant_new_boolean(powered)),
             [impl, request, done = std::move(done)](const foundation::Result<void>& result) {
               if (request == impl->powerRequest) {
                 impl->requestedPower.reset();
                 impl->update();
               }
               if (done) {
                 done(result);
               }
             });
}

void Bluetooth::setDiscovering(bool discovering, Completion done) {
  impl_->call(impl_->adapter, kAdapter, discovering ? "StartDiscovery" : "StopDiscovery", nullptr,
              std::move(done));
}

void Bluetooth::pair(const std::string& path, Completion done) {
  Impl* impl = impl_.get();
  impl->call(path, kDevice, "Pair", nullptr,
             [impl, path, done = std::move(done)](const foundation::Result<void>& paired) {
               if (!paired) {
                 if (done) {
                   done(paired);
                 }
                 return;
               }
               impl->call(path, "org.freedesktop.DBus.Properties", "Set",
                          g_variant_new("(ssv)", kDevice, "Trusted", g_variant_new_boolean(TRUE)),
                          {});
               impl->call(path, kDevice, "Connect", nullptr, done);
             });
}

void Bluetooth::connect(const std::string& path, Completion done) {
  impl_->call(path, kDevice, "Connect", nullptr, std::move(done));
}

void Bluetooth::disconnect(const std::string& path, Completion done) {
  impl_->call(path, kDevice, "Disconnect", nullptr, std::move(done));
}

void Bluetooth::remove(const std::string& path, Completion done) {
  impl_->call(impl_->adapter, kAdapter, "RemoveDevice", g_variant_new("(o)", path.c_str()),
              std::move(done));
}

void Bluetooth::confirm(std::uint64_t request, bool accepted) {
  if (impl_->pairing && impl_->pairing->id == request) {
    impl_->answer(accepted);
    impl_->update();
  }
}

}  // namespace veyrune::services
