// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Notifications/Notifications.h"

#include <algorithm>
#include <map>
#include <string_view>

#include "Foundation/Gio.h"
#include "Foundation/Text.h"
#include "Services/Mapping.h"

namespace veyrune::services {
namespace {

constexpr const char* kName = "org.freedesktop.Notifications";
constexpr const char* kPath = "/org/freedesktop/Notifications";

// Limits on what one sender, or many, can make the shell keep.
constexpr std::size_t kMaximumCount = 16;
constexpr std::size_t kMaximumActions = 3;
constexpr std::size_t kNameBytes = 128;
constexpr std::size_t kKeyBytes = 128;
constexpr std::size_t kPathBytes = 1024;
constexpr std::size_t kSummaryBytes = 256;
constexpr std::size_t kBodyBytes = 1024;

// Why a notification was closed, as NotificationClosed reports it.
enum class Reason : std::uint32_t { Expired = 1, Dismissed = 2, Closed = 3, Undefined = 4 };

constexpr const char* kInterface = R"(<node>
  <interface name="org.freedesktop.Notifications">
    <method name="GetCapabilities">
      <arg type="as" direction="out"/>
    </method>
    <method name="Notify">
      <arg type="s" direction="in"/>
      <arg type="u" direction="in"/>
      <arg type="s" direction="in"/>
      <arg type="s" direction="in"/>
      <arg type="s" direction="in"/>
      <arg type="as" direction="in"/>
      <arg type="a{sv}" direction="in"/>
      <arg type="i" direction="in"/>
      <arg type="u" direction="out"/>
    </method>
    <method name="CloseNotification">
      <arg type="u" direction="in"/>
    </method>
    <method name="GetServerInformation">
      <arg type="s" direction="out"/>
      <arg type="s" direction="out"/>
      <arg type="s" direction="out"/>
      <arg type="s" direction="out"/>
    </method>
    <signal name="NotificationClosed">
      <arg type="u"/>
      <arg type="u"/>
    </signal>
    <signal name="ActionInvoked">
      <arg type="u"/>
      <arg type="s"/>
    </signal>
  </interface>
</node>)";

}  // namespace

struct Notifications::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  foundation::MainLoop& loop;
  std::optional<std::vector<Notification>> list;
  Signal changed;
  std::map<std::uint32_t, foundation::Source> timers;
  std::uint32_t lastId = 0;
  foundation::Handle<GDBusNodeInfo, g_dbus_node_info_unref> node;
  foundation::GObjectPtr<GDBusConnection> bus;
  guint object = 0;
  guint name = 0;

  ~Impl() {
    if (object != 0) {
      g_dbus_connection_unregister_object(bus.get(), object);
    }
    if (name != 0) {
      g_bus_unown_name(name);
    }
  }

  std::vector<Notification>::iterator find(std::uint32_t id) {
    return std::ranges::find(*list, id, &Notification::id);
  }

  bool has(std::uint32_t id) { return list && find(id) != list->end(); }

  void emit(const char* signal, GVariant* parameters) {
    g_dbus_connection_emit_signal(bus.get(), nullptr, kPath, kName, signal, parameters, nullptr);
  }

  // Removes one and tells its sender. The list is not announced.
  void remove(std::uint32_t id, Reason reason) {
    list->erase(find(id));
    timers.erase(id);
    emit("NotificationClosed", g_variant_new("(uu)", id, static_cast<guint32>(reason)));
  }

  void close(std::uint32_t id, Reason reason) {
    if (has(id)) {
      remove(id, reason);
      changed.emit();
    }
  }

  std::uint32_t notify(GVariant* parameters) {
    const char* appName = nullptr;
    const char* appIcon = nullptr;
    const char* summary = nullptr;
    const char* body = nullptr;
    const char** actions = nullptr;
    GVariant* rawHints = nullptr;
    guint32 replaces = 0;
    gint32 expiry = -1;
    g_variant_get(parameters, "(&su&s&s&s^a&s@a{sv}i)", &appName, &replaces, &appIcon, &summary,
                  &body, &actions, &rawHints, &expiry);
    const foundation::Handle<const char*, g_free> ownedActions(actions);
    const foundation::GVariantPtr hints(rawHints);

    Notification next;
    next.appName = displayText(appName, kNameBytes);
    next.appIcon = displayText(appIcon, kPathBytes);
    next.summary = displayText(summary, kSummaryBytes);
    next.body = displayText(body, kBodyBytes, Newlines::Keep);
    const char* desktopEntry = nullptr;
    if (g_variant_lookup(hints.get(), "desktop-entry", "&s", &desktopEntry)) {
      next.desktopEntry = displayText(desktopEntry, kNameBytes);
    }
    guchar urgency = 1;
    next.critical = g_variant_lookup(hints.get(), "urgency", "y", &urgency) && urgency == 2;
    // Pairs of a key and its label.
    for (std::size_t i = 0; actions[i] != nullptr && actions[i + 1] != nullptr &&
                            next.actions.size() < kMaximumActions;
         i += 2) {
      // A longer key could not be sent back as it was.
      if (std::string_view(actions[i]).size() <= kKeyBytes) {
        next.actions.push_back({actions[i], displayText(actions[i + 1], kNameBytes)});
      }
    }

    if (has(replaces)) {
      next.id = replaces;
      list->erase(find(replaces));
    } else {
      do {
        next.id = ++lastId;
      } while (next.id == 0 || has(next.id));
    }
    const std::uint32_t id = next.id;
    list->insert(list->begin(), std::move(next));
    timers.erase(id);
    if (const auto timeout = notificationTimeout(expiry, list->front().critical)) {
      timers[id] = loop.after(*timeout, [this, id] { close(id, Reason::Expired); });
    }
    while (list->size() > kMaximumCount) {
      remove(list->back().id, Reason::Undefined);
    }
    changed.emit();
    return id;
  }

  static void call(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
                   GVariant* parameters, GDBusMethodInvocation* invocation, gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    const std::string_view called = method;
    if (!impl->list) {
      g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.Failed",
                                                 "the service is not running");
    } else if (called == "Notify") {
      const std::uint32_t id = impl->notify(parameters);
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(u)", id));
    } else if (called == "CloseNotification") {
      guint32 id = 0;
      g_variant_get(parameters, "(u)", &id);
      impl->close(id, Reason::Closed);
      g_dbus_method_invocation_return_value(invocation, nullptr);
    } else if (called == "GetCapabilities") {
      const char* const capabilities[] = {"actions", "body", nullptr};
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(^as)", capabilities));
    } else {  // GetServerInformation, the only other method of the interface
      g_dbus_method_invocation_return_value(
          invocation, g_variant_new("(ssss)", "Veyrune", "Veyrune", "1", "1.2"));
    }
  }

  static void acquiredBus(GDBusConnection* connection, const gchar*, gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    static const GDBusInterfaceVTable methods{call, nullptr, nullptr, {}};
    GError* error = nullptr;
    impl->bus.reset(static_cast<GDBusConnection*>(g_object_ref(connection)));
    impl->object = g_dbus_connection_register_object(connection, kPath, impl->node->interfaces[0],
                                                     &methods, impl, nullptr, &error);
    if (impl->object == 0) {
      g_warning("%s", busError("notifications", foundation::GErrorPtr(error)).describe().c_str());
    }
  }

  static void acquiredName(GDBusConnection*, const gchar*, gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    if (impl->object != 0 && !impl->list) {
      impl->list.emplace();
      impl->changed.emit();
    }
  }

  static void lostName(GDBusConnection*, const gchar*, gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    g_warning("notifications: %s belongs to another program", kName);
    if (impl->list) {
      impl->list.reset();
      impl->timers.clear();
      impl->changed.emit();
    }
  }
};

Notifications::Notifications(foundation::MainLoop& loop) : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  impl->node.reset(g_dbus_node_info_new_for_xml(kInterface, nullptr));
  impl->name = g_bus_own_name(G_BUS_TYPE_SESSION, kName, G_BUS_NAME_OWNER_FLAGS_NONE,
                              Impl::acquiredBus, Impl::acquiredName, Impl::lostName, impl, nullptr);
}

Notifications::~Notifications() = default;

const std::optional<std::vector<Notification>>& Notifications::list() const { return impl_->list; }

Signal& Notifications::changed() { return impl_->changed; }

void Notifications::dismiss(std::uint32_t id) { impl_->close(id, Reason::Dismissed); }

void Notifications::invoke(std::uint32_t id, const std::string& actionKey) {
  if (!impl_->has(id)) {
    return;
  }
  const Notification& notification = *impl_->find(id);
  if (std::ranges::find(notification.actions, actionKey, &NotificationAction::key) ==
      notification.actions.end()) {
    return;
  }
  impl_->emit("ActionInvoked", g_variant_new("(us)", id, actionKey.c_str()));
  impl_->close(id, Reason::Dismissed);
}

}  // namespace veyrune::services
