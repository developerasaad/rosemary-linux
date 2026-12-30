// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Network.h"

#include <NetworkManager.h>
#include <nm-secret-agent-old.h>

#include <algorithm>
#include <cstring>
#include <set>

#include "Foundation/SignalConnection.h"
#include "Services/Gio.h"
#include "Services/Text.h"

namespace veyrune::services {
namespace {

constexpr const char* kSecurityAgent = "org.veyrune.Shell";
constexpr const char* kWifiSecuritySetting = "802-11-wireless-security";

// What NetworkManager is told when there is no password. These are the D-Bus
// names of NMSecretAgentError, whose quark libnm does not export.
#define VEYRUNE_SECRET_ERROR "org.freedesktop.NetworkManager.SecretManager."
constexpr const char* kUserCanceled = VEYRUNE_SECRET_ERROR "UserCanceled";
constexpr const char* kAgentCanceled = VEYRUNE_SECRET_ERROR "AgentCanceled";
constexpr const char* kNoSecrets = VEYRUNE_SECRET_ERROR "NoSecrets";
#undef VEYRUNE_SECRET_ERROR

std::string ssidOf(GBytes* bytes) {
  if (bytes == nullptr) {
    return {};
  }
  gsize size = 0;
  const auto* data = static_cast<const char*>(g_bytes_get_data(bytes, &size));
  return data != nullptr ? std::string(data, size) : std::string();
}

std::string profileSsid(NMConnection* connection) {
  NMSettingWireless* wireless = nm_connection_get_setting_wireless(connection);
  return wireless != nullptr ? ssidOf(nm_setting_wireless_get_ssid(wireless)) : std::string();
}

WifiSecurity securityOf(NMAccessPoint* point) {
  return wifiSecurity(static_cast<std::uint32_t>(nm_access_point_get_flags(point)),
                      static_cast<std::uint32_t>(nm_access_point_get_wpa_flags(point)),
                      static_cast<std::uint32_t>(nm_access_point_get_rsn_flags(point)));
}

std::vector<NMDevice*> wifiDevices(NMClient* client) {
  std::vector<NMDevice*> found;
  const GPtrArray* devices = nm_client_get_devices(client);
  for (guint i = 0; devices != nullptr && i < devices->len; ++i) {
    auto* device = static_cast<NMDevice*>(g_ptr_array_index(devices, i));
    if (NM_IS_DEVICE_WIFI(device)) {
      found.push_back(device);
    }
  }
  return found;
}

std::vector<NMAccessPoint*> accessPoints(NMDevice* device) {
  std::vector<NMAccessPoint*> found;
  const GPtrArray* points = nm_device_wifi_get_access_points(NM_DEVICE_WIFI(device));
  for (guint i = 0; points != nullptr && i < points->len; ++i) {
    found.push_back(static_cast<NMAccessPoint*>(g_ptr_array_index(points, i)));
  }
  return found;
}

Connectivity connectivityOf(NMState state) {
  switch (state) {
    case NM_STATE_CONNECTED_GLOBAL:
      return Connectivity::Connected;
    case NM_STATE_CONNECTED_LOCAL:
    case NM_STATE_CONNECTED_SITE:
      return Connectivity::Limited;
    case NM_STATE_CONNECTING:
      return Connectivity::Connecting;
    default:
      return Connectivity::Disconnected;
  }
}

// A request of NetworkManager that is waiting for the user.
struct PendingSecrets {
  SecretRequest request;
  std::string path;
  const char* key = "psk";
  foundation::GObjectPtr<NMConnection> connection;
  NMSecretAgentOldGetSecretsFunc callback = nullptr;
  gpointer data = nullptr;
};

// The activation that a call of connect() is waiting for.
struct Attempt {
  std::uint64_t id = 0;
  std::string name;
  bool created = false;  // connect() added the profile
  Completion done;
  foundation::GObjectPtr<NMActiveConnection> active;
  foundation::SignalConnection stateChanged;
};

}  // namespace

struct Network::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  foundation::MainLoop& loop;
  std::optional<NetworkState> state;
  Signal changed;
  foundation::GObjectPtr<NMClient> client;
  std::vector<foundation::SignalConnection> clientSignals;
  std::vector<foundation::SignalConnection> deviceSignals;
  foundation::Source pendingUpdate;
  foundation::GObjectPtr<NMSecretAgentOld> agent;
  std::optional<PendingSecrets> secrets;
  std::unique_ptr<Attempt> attempt;
  std::uint64_t lastId = 0;
  Cancellable cancellable;

  ~Impl() {
    if (agent) {
      answer(kAgentCanceled, "the agent is closing");
      nm_secret_agent_old_destroy(agent.get());
    }
  }

  // Changes arrive one object at a time, so they are gathered first.
  void scheduleUpdate() {
    if (!pendingUpdate) {
      pendingUpdate = loop.after(std::chrono::milliseconds(0), [this] {
        pendingUpdate.reset();
        update();
      });
    }
  }

  void watch(std::vector<foundation::SignalConnection>& into, gpointer object, const char* signal,
             GCallback handler) {
    into.emplace_back(object, signal, handler, this);
  }

  void start(NMClient* created) {
    client.reset(created);
    for (const char* signal : {"notify::nm-running", "notify::wireless-enabled",
                               "notify::wireless-hardware-enabled", "notify::state"}) {
      watch(clientSignals, created, signal, G_CALLBACK((onSignal1<Impl, &Impl::scheduleUpdate>)));
    }
    for (const char* signal :
         {"device-added", "device-removed", "connection-added", "connection-removed"}) {
      watch(clientSignals, created, signal, G_CALLBACK((onSignal1<Impl, &Impl::scheduleUpdate>)));
    }
    update();
  }

  // Devices and access points come and go, so their handlers are set up anew.
  void watchDevices() {
    deviceSignals.clear();
    for (NMDevice* device : wifiDevices(client.get())) {
      for (const char* signal : {"access-point-added", "access-point-removed"}) {
        watch(deviceSignals, device, signal, G_CALLBACK((onSignal1<Impl, &Impl::scheduleUpdate>)));
      }
      for (const char* signal : {"notify::active-access-point", "notify::state"}) {
        watch(deviceSignals, device, signal, G_CALLBACK((onSignal1<Impl, &Impl::scheduleUpdate>)));
      }
      for (NMAccessPoint* point : accessPoints(device)) {
        watch(deviceSignals, point, "notify", G_CALLBACK((onSignal1<Impl, &Impl::scheduleUpdate>)));
      }
    }
  }

  NetworkState read() const {
    NetworkState next;
    next.connectivity = connectivityOf(nm_client_get_state(client.get()));
    next.wifiEnabled = nm_client_wireless_get_enabled(client.get()) != FALSE;
    next.wifiHardwareEnabled = nm_client_wireless_hardware_get_enabled(client.get()) != FALSE;

    std::set<std::string> known;
    const GPtrArray* profiles = nm_client_get_connections(client.get());
    for (guint i = 0; profiles != nullptr && i < profiles->len; ++i) {
      auto ssid = profileSsid(static_cast<NMConnection*>(g_ptr_array_index(profiles, i)));
      if (!ssid.empty()) {
        known.insert(std::move(ssid));
      }
    }

    std::vector<AccessPoint> points;
    for (NMDevice* device : wifiDevices(client.get())) {
      next.wifiPresent = true;
      NMAccessPoint* current = nm_device_wifi_get_active_access_point(NM_DEVICE_WIFI(device));
      const std::string currentSsid =
          current != nullptr ? ssidOf(nm_access_point_get_ssid(current)) : std::string();
      const NMDeviceState deviceState = nm_device_get_state(device);
      for (NMAccessPoint* point : accessPoints(device)) {
        AccessPoint entry;
        entry.ssid = ssidOf(nm_access_point_get_ssid(point));
        entry.strength = nm_access_point_get_strength(point);
        entry.security = securityOf(point);
        const bool used = current != nullptr && entry.ssid == currentSsid;
        entry.active = used && deviceState == NM_DEVICE_STATE_ACTIVATED;
        entry.connecting = used && deviceState >= NM_DEVICE_STATE_PREPARE &&
                           deviceState < NM_DEVICE_STATE_ACTIVATED;
        points.push_back(std::move(entry));
      }
    }
    next.networks = mergeNetworks(points, known);
    if (secrets) {
      next.secretRequest = secrets->request;
    }
    return next;
  }

  void update() {
    std::optional<NetworkState> next;
    if (client && nm_client_get_nm_running(client.get())) {
      watchDevices();
      next = read();
    } else {
      deviceSignals.clear();
      answer(kAgentCanceled, "NetworkManager stopped");
      fail("NetworkManager stopped");
    }
    if (next != state) {
      state = std::move(next);
      changed.emit();
    }
  }

  // Tells the caller and lets views return to the actual state.
  void report(const Completion& done, std::optional<std::string> error) {
    if (error) {
      changed.emit();
    }
    if (done) {
      done(error ? foundation::Result<void>(foundation::Error{"network", *error})
                 : foundation::Result<void>());
    }
  }

  void setWifiEnabled(bool enabled, Completion done) {
    if (!state) {
      refuse(std::move(done), "NetworkManager is not running");
      return;
    }
    nm_client_dbus_set_property(
        client.get(), NM_DBUS_PATH, NM_DBUS_INTERFACE, "WirelessEnabled",
        g_variant_new_boolean(enabled), -1, cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(),
                     [this, done = std::move(done)](GObject*, GAsyncResult* result) {
                       GError* error = nullptr;
                       nm_client_dbus_set_property_finish(client.get(), result, &error);
                       report(done, message(error));
                     }));
  }

  static std::optional<std::string> message(GError* error) {
    if (error == nullptr) {
      return std::nullopt;
    }
    return busError("network", foundation::GErrorPtr(error)).message;
  }

  void refuse(Completion done, const char* why) {
    complete(cancellable.get(), std::move(done), foundation::Error{"network", why});
  }

  void scan(Completion done) {
    const auto devices = state ? wifiDevices(client.get()) : std::vector<NMDevice*>();
    if (devices.empty()) {
      refuse(std::move(done), "there is no Wi-Fi device");
      return;
    }
    struct Scan {
      std::size_t remaining;
      std::optional<std::string> error;
      Completion done;
    };
    auto shared = std::make_shared<Scan>(Scan{devices.size(), std::nullopt, std::move(done)});
    for (NMDevice* device : devices) {
      nm_device_wifi_request_scan_async(
          NM_DEVICE_WIFI(device), cancellable.get(), finishAsync,
          pendingAsync(cancellable.get(), [this, shared](GObject* source, GAsyncResult* result) {
            GError* error = nullptr;
            nm_device_wifi_request_scan_finish(NM_DEVICE_WIFI(source), result, &error);
            if (auto failure = message(error)) {
              shared->error = std::move(failure);
            }
            if (--shared->remaining == 0) {
              report(shared->done, shared->error);
            }
          }));
    }
  }

  void connect(const std::string& ssid, Completion done) {
    if (!state) {
      refuse(std::move(done), "NetworkManager is not running");
      return;
    }
    // The strongest access point of the network, and its device.
    NMDevice* device = nullptr;
    NMAccessPoint* point = nullptr;
    for (NMDevice* candidate : wifiDevices(client.get())) {
      for (NMAccessPoint* each : accessPoints(candidate)) {
        if (ssidOf(nm_access_point_get_ssid(each)) == ssid &&
            (point == nullptr ||
             nm_access_point_get_strength(each) > nm_access_point_get_strength(point))) {
          device = candidate;
          point = each;
        }
      }
    }
    if (ssid.empty() || point == nullptr) {
      refuse(std::move(done), "the network is not in range");
      return;
    }

    NMConnection* profile = nullptr;
    const GPtrArray* profiles = nm_client_get_connections(client.get());
    for (guint i = 0; profiles != nullptr && i < profiles->len && profile == nullptr; ++i) {
      auto* each = static_cast<NMConnection*>(g_ptr_array_index(profiles, i));
      if (profileSsid(each) == ssid) {
        profile = each;
      }
    }
    if (profile == nullptr && securityOf(point) == WifiSecurity::Enterprise) {
      refuse(std::move(done), "enterprise networks need a saved profile");
      return;
    }

    fail("another connection was requested");
    attempt = std::make_unique<Attempt>();
    attempt->id = ++lastId;
    attempt->name = displayText(ssid, 128);
    attempt->created = profile == nullptr;
    attempt->done = std::move(done);
    const char* path = nm_object_get_path(NM_OBJECT(point));
    const gpointer pending = pendingAsync(
        cancellable.get(), [this, id = attempt->id, created = attempt->created](
                               GObject*, GAsyncResult* result) { started(id, created, result); });
    if (profile != nullptr) {
      nm_client_activate_connection_async(client.get(), profile, device, path, cancellable.get(),
                                          finishAsync, pending);
    } else {
      // NetworkManager completes the profile from the access point.
      nm_client_add_and_activate_connection_async(client.get(), nullptr, device, path,
                                                  cancellable.get(), finishAsync, pending);
    }
  }

  void started(std::uint64_t id, bool created, GAsyncResult* result) {
    GError* error = nullptr;
    foundation::GObjectPtr<NMActiveConnection> active(
        created ? nm_client_add_and_activate_connection_finish(client.get(), result, &error)
                : nm_client_activate_connection_finish(client.get(), result, &error));
    const auto failure = message(error);
    if (!attempt || attempt->id != id) {
      return;
    }
    if (!active) {
      fail(failure.value_or("could not connect"));
      return;
    }
    attempt->active = std::move(active);
    attempt->stateChanged = foundation::SignalConnection(
        attempt->active.get(), "notify::state", G_CALLBACK((onSignal1<Impl, &Impl::check>)), this);
    check();
  }

  void check() {
    if (!attempt || !attempt->active) {
      return;
    }
    const NMActiveConnectionState current = nm_active_connection_get_state(attempt->active.get());
    if (current == NM_ACTIVE_CONNECTION_STATE_ACTIVATED) {
      const auto finished = std::move(attempt);
      report(finished->done, std::nullopt);
    } else if (current == NM_ACTIVE_CONNECTION_STATE_DEACTIVATED) {
      NMRemoteConnection* profile = nm_active_connection_get_connection(attempt->active.get());
      // A profile that never worked would be tried again and again.
      if (attempt->created && profile != nullptr) {
        nm_remote_connection_delete_async(profile, nullptr, nullptr, nullptr);
      }
      fail("could not connect to " + attempt->name);
    }
  }

  void fail(const std::string& why) {
    if (attempt) {
      const auto finished = std::move(attempt);
      report(finished->done, why);
    }
  }

  // Ends the waiting secret request without a password.
  void answer(const char* name, const char* why) {
    if (!secrets) {
      return;
    }
    const PendingSecrets pending = std::move(*secrets);
    secrets.reset();
    reply(pending.connection.get(), pending.callback, pending.data, name, why);
    scheduleUpdate();
  }

  void reply(NMConnection* connection, NMSecretAgentOldGetSecretsFunc callback, gpointer data,
             const char* name, const char* why) {
    const foundation::GErrorPtr error(g_dbus_error_new_for_dbus_error(name, why));
    callback(agent.get(), connection, nullptr, error.get(), data);
  }

  void requestSecrets(NMConnection* connection, const char* path, const char* setting,
                      NMSecretAgentGetSecretsFlags flags, NMSecretAgentOldGetSecretsFunc callback,
                      gpointer data) {
    const bool interactive =
        (static_cast<guint>(flags) &
         static_cast<guint>(NM_SECRET_AGENT_GET_SECRETS_FLAG_ALLOW_INTERACTION)) != 0;
    NMSettingWirelessSecurity* security = nm_connection_get_setting_wireless_security(connection);
    const char* management =
        security != nullptr ? nm_setting_wireless_security_get_key_mgmt(security) : nullptr;
    PendingSecrets pending;
    if (interactive && std::strcmp(setting, kWifiSecuritySetting) == 0 && management != nullptr) {
      if (std::strcmp(management, "wpa-psk") == 0) {
        pending.request.security = WifiSecurity::Wpa2;
      } else if (std::strcmp(management, "sae") == 0) {
        pending.request.security = WifiSecurity::Wpa3;
      } else if (std::strcmp(management, "none") == 0) {
        pending.request.security = WifiSecurity::Wep;
        pending.key = "wep-key0";
      } else {
        management = nullptr;
      }
    } else {
      management = nullptr;
    }
    if (management == nullptr) {
      reply(connection, callback, data, kNoSecrets, "only Wi-Fi passwords can be asked for");
      return;
    }
    answer(kAgentCanceled, "replaced by a newer request");
    pending.request.id = ++lastId;
    pending.request.networkName = displayText(profileSsid(connection), 128);
    pending.request.retry = (static_cast<guint>(flags) &
                             static_cast<guint>(NM_SECRET_AGENT_GET_SECRETS_FLAG_REQUEST_NEW)) != 0;
    pending.path = path;
    pending.connection.reset(static_cast<NMConnection*>(g_object_ref(connection)));
    pending.callback = callback;
    pending.data = data;
    secrets = std::move(pending);
    scheduleUpdate();
  }

  foundation::Result<void> providePassword(std::uint64_t id, std::string_view password) {
    if (!secrets || secrets->request.id != id) {
      return foundation::Error{"network", "the password is no longer needed"};
    }
    if (!acceptsPassword(secrets->request.security, password)) {
      return foundation::Error{"network", "this is not a valid password for the network"};
    }
    const PendingSecrets pending = std::move(*secrets);
    secrets.reset();
    std::string secret(password);
    GVariantBuilder setting;
    g_variant_builder_init(&setting, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&setting, "{sv}", pending.key, g_variant_new_string(secret.c_str()));
    explicit_bzero(secret.data(), secret.size());
    GVariantBuilder settings;
    g_variant_builder_init(&settings, G_VARIANT_TYPE("a{sa{sv}}"));
    g_variant_builder_add(&settings, "{sa{sv}}", kWifiSecuritySetting, &setting);
    // The callback takes over the floating value.
    pending.callback(agent.get(), pending.connection.get(), g_variant_builder_end(&settings),
                     nullptr, pending.data);
    scheduleUpdate();
    return {};
  }

  // The secret agent is a subclass of NMSecretAgentOld.
  struct Agent {
    NMSecretAgentOld parent;
    Impl* owner;
  };

  static Impl* ownerOf(NMSecretAgentOld* self) { return reinterpret_cast<Agent*>(self)->owner; }

  static void getSecrets(NMSecretAgentOld* self, NMConnection* connection, const char* path,
                         const char* setting, const char**, NMSecretAgentGetSecretsFlags flags,
                         NMSecretAgentOldGetSecretsFunc callback, gpointer data) {
    ownerOf(self)->requestSecrets(connection, path, setting, flags, callback, data);
  }

  static void cancelGetSecrets(NMSecretAgentOld* self, const char* path, const char* setting) {
    Impl* impl = ownerOf(self);
    if (impl->secrets && impl->secrets->path == path &&
        std::strcmp(setting, kWifiSecuritySetting) == 0) {
      impl->answer(kAgentCanceled, "cancelled by NetworkManager");
    }
  }

  // NetworkManager stores the passwords itself, so there is nothing to do.
  static void saveSecrets(NMSecretAgentOld* self, NMConnection* connection, const char*,
                          NMSecretAgentOldSaveSecretsFunc callback, gpointer data) {
    callback(self, connection, nullptr, data);
  }

  static void deleteSecrets(NMSecretAgentOld* self, NMConnection* connection, const char*,
                            NMSecretAgentOldDeleteSecretsFunc callback, gpointer data) {
    callback(self, connection, nullptr, data);
  }

  static void initialiseClass(gpointer type, gpointer) {
    auto* agentClass = static_cast<NMSecretAgentOldClass*>(type);
    agentClass->get_secrets = getSecrets;
    agentClass->cancel_get_secrets = cancelGetSecrets;
    agentClass->save_secrets = saveSecrets;
    agentClass->delete_secrets = deleteSecrets;
  }

  static GType agentType() {
    static const GType type = g_type_register_static_simple(
        nm_secret_agent_old_get_type(), "VeyruneSecretAgent", sizeof(NMSecretAgentOldClass),
        initialiseClass, sizeof(Agent), nullptr, GTypeFlags{});
    return type;
  }

  void startAgent() {
    agent.reset(static_cast<NMSecretAgentOld*>(
        g_object_new(agentType(), NM_SECRET_AGENT_OLD_IDENTIFIER, kSecurityAgent, nullptr)));
    reinterpret_cast<Agent*>(agent.get())->owner = this;
    // It registers with NetworkManager, also after that restarts.
    g_async_initable_init_async(
        G_ASYNC_INITABLE(agent.get()), G_PRIORITY_DEFAULT, cancellable.get(), finishAsync,
        pendingAsync(cancellable.get(), [](GObject* source, GAsyncResult* result) {
          GError* error = nullptr;
          g_async_initable_init_finish(G_ASYNC_INITABLE(source), result, &error);
          if (const auto failure = message(error)) {
            g_warning("network: no secret agent: %s", failure->c_str());
          }
        }));
  }
};

Network::Network(foundation::MainLoop& loop) : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  impl->startAgent();
  nm_client_new_async(impl->cancellable.get(), finishAsync,
                      pendingAsync(impl->cancellable.get(), [impl](GObject*, GAsyncResult* result) {
                        GError* error = nullptr;
                        NMClient* client = nm_client_new_finish(result, &error);
                        if (const auto failure = Impl::message(error)) {
                          g_warning("network: %s", failure->c_str());
                        }
                        if (client != nullptr) {
                          impl->start(client);
                        }
                      }));
}

Network::~Network() = default;

const std::optional<NetworkState>& Network::state() const { return impl_->state; }

Signal& Network::changed() { return impl_->changed; }

void Network::setWifiEnabled(bool enabled, Completion done) {
  impl_->setWifiEnabled(enabled, std::move(done));
}

void Network::scan(Completion done) { impl_->scan(std::move(done)); }

void Network::connect(const std::string& ssid, Completion done) {
  impl_->connect(ssid, std::move(done));
}

foundation::Result<void> Network::providePassword(std::uint64_t request,
                                                  std::string_view password) {
  return impl_->providePassword(request, password);
}

void Network::cancelPassword(std::uint64_t request) {
  if (impl_->secrets && impl_->secrets->request.id == request) {
    impl_->answer(kUserCanceled, "cancelled by the user");
  }
}

}  // namespace veyrune::services
