// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Notifications/Notifications.h"

#include <algorithm>
#include <map>
#include <memory>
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
    <signal name="ActivationToken">
      <arg type="u"/>
      <arg type="s"/>
    </signal>
  </interface>
</node>)";

// The server's list for the applications of the session, such as Settings.
constexpr const char* kListPath = "/org/veyrune/Notifications";
constexpr const char* kListInterface = "org.veyrune.Notifications1";
constexpr const char* kListType = "(a(usssssbbisa(ss)))";
constexpr const char* kListXml = R"xml(<node>
  <interface name="org.veyrune.Notifications1">
    <method name="List">
      <arg type="a(usssssbbisa(ss))" direction="out"/>
    </method>
    <method name="Dismiss">
      <arg type="u" direction="in"/>
    </method>
    <method name="Invoke">
      <arg type="u" direction="in"/>
      <arg type="s" direction="in"/>
    </method>
    <signal name="Changed"/>
  </interface>
</node>)xml";

GVariant* packList(const std::optional<std::vector<Notification>>& list) {
  GVariantBuilder all;
  g_variant_builder_init(&all, G_VARIANT_TYPE("a(usssssbbisa(ss))"));
  if (list) {
    for (const Notification& each : *list) {
      GVariantBuilder actions;
      g_variant_builder_init(&actions, G_VARIANT_TYPE("a(ss)"));
      for (const NotificationAction& action : each.actions) {
        g_variant_builder_add(&actions, "(ss)", action.key.c_str(), action.label.c_str());
      }
      g_variant_builder_add(&all, "(usssssbbisa(ss))", each.id, each.appName.c_str(),
                            each.appIcon.c_str(), each.desktopEntry.c_str(), each.summary.c_str(),
                            each.body.c_str(), static_cast<gboolean>(each.critical),
                            static_cast<gboolean>(each.ongoing), each.progress, each.kind.c_str(),
                            &actions);
    }
  }
  return g_variant_new("(a(usssssbbisa(ss)))", &all);
}

std::vector<Notification> unpackList(GVariant* reply) {
  std::vector<Notification> list;
  const foundation::GVariantPtr all(g_variant_get_child_value(reply, 0));
  GVariantIter items;
  g_variant_iter_init(&items, all.get());
  guint32 id = 0;
  const char* appName = nullptr;
  const char* appIcon = nullptr;
  const char* desktopEntry = nullptr;
  const char* summary = nullptr;
  const char* body = nullptr;
  gboolean critical = FALSE;
  gboolean ongoing = FALSE;
  gint32 progress = -1;
  const char* kind = nullptr;
  GVariantIter* actions = nullptr;
  while (g_variant_iter_next(&items, "(u&s&s&s&s&sbbi&sa(ss))", &id, &appName, &appIcon,
                             &desktopEntry, &summary, &body, &critical, &ongoing, &progress, &kind,
                             &actions)) {
    Notification next{.id = id,
                      .appName = appName,
                      .appIcon = appIcon,
                      .desktopEntry = desktopEntry,
                      .summary = summary,
                      .body = body,
                      .actions = {},
                      .critical = critical != FALSE,
                      .ongoing = ongoing != FALSE,
                      .progress = progress,
                      .kind = kind};
    const char* key = nullptr;
    const char* label = nullptr;
    while (g_variant_iter_next(actions, "(&s&s)", &key, &label)) {
      next.actions.push_back({key, label});
    }
    g_variant_iter_free(actions);
    list.push_back(std::move(next));
  }
  return list;
}

}  // namespace

struct Notifications::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  foundation::MainLoop& loop;
  std::optional<std::vector<Notification>> list;
  Signal changed;
  std::map<std::uint32_t, foundation::Source> timers;
  std::map<std::uint32_t, std::string> workers;  // the senders of work under way
  guint owners = 0;
  std::uint32_t lastId = 0;
  foundation::Handle<GDBusNodeInfo, g_dbus_node_info_unref> node;
  foundation::GObjectPtr<GDBusConnection> bus;
  guint object = 0;
  guint name = 0;
  Role role = Role::System;
  // Of the server: the list's object for the applications.
  foundation::Handle<GDBusNodeInfo, g_dbus_node_info_unref> listNode;
  guint listObject = 0;
  Subscription announce;
  // Of an application: the signals that it follows.
  guint follow = 0;
  guint owner = 0;
  foundation::Handle<GCancellable, g_object_unref> cancellable{g_cancellable_new()};

  void fetch() {
    g_dbus_connection_call(
        bus.get(), kName, kListPath, kListInterface, "List", nullptr, G_VARIANT_TYPE(kListType),
        G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, cancellable.get(),
        [](GObject* source, GAsyncResult* result, gpointer data) {
          GError* error = nullptr;
          const foundation::GVariantPtr reply(
              g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error));
          if (!reply) {
            // Cancelled as the object went, or there is no server: nothing to show.
            g_clear_error(&error);
            return;
          }
          auto* impl = static_cast<Impl*>(data);
          impl->list = unpackList(reply.get());
          impl->changed.emit();
        },
        this);
  }
  void request(const char* method, GVariant* arguments) {
    g_dbus_connection_call(bus.get(), kName, kListPath, kListInterface, method, arguments, nullptr,
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr, nullptr, nullptr);
  }
  void connectClient() {
    bus.reset(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr));
    if (!bus) {
      return;
    }
    follow = g_dbus_connection_signal_subscribe(
        bus.get(), kName, kListInterface, "Changed", kListPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*,
           gpointer data) { static_cast<Impl*>(data)->fetch(); },
        this, nullptr);
    fetch();
  }
  static void listCall(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                       const gchar* method, GVariant* parameters, GDBusMethodInvocation* invocation,
                       gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    const std::string_view called = method;
    if (called == "List") {
      g_dbus_method_invocation_return_value(invocation, packList(impl->list));
      return;
    }
    guint32 id = 0;
    if (called == "Dismiss") {
      g_variant_get(parameters, "(u)", &id);
      if (!impl->has(id) || !impl->find(id)->ongoing) {
        impl->close(id, Reason::Dismissed);
      }
    } else {  // Invoke
      const char* key = nullptr;
      g_variant_get(parameters, "(u&s)", &id, &key);
      impl->invoke(id, key);
    }
    g_dbus_method_invocation_return_value(invocation, nullptr);
  }
  void invoke(std::uint32_t id, const std::string& actionKey) {
    if (!has(id)) {
      return;
    }
    const Notification& notification = *find(id);
    if (std::ranges::find(notification.actions, actionKey, &NotificationAction::key) ==
        notification.actions.end()) {
      return;
    }
    // Work under way stays; its actions control it.
    const bool ongoing = notification.ongoing;
    if (!tokens || ongoing) {
      emit("ActionInvoked", g_variant_new("(us)", id, actionKey.c_str()));
      if (!ongoing) {
        close(id, Reason::Dismissed);
      }
      return;
    }
    // The sender may then raise its window.
    tokens([this, guard = std::weak_ptr<bool>(alive), id, actionKey](const std::string& token) {
      if (guard.expired() || !has(id)) {
        return;
      }
      if (!token.empty()) {
        emit("ActivationToken", g_variant_new("(us)", id, token.c_str()));
      }
      emit("ActionInvoked", g_variant_new("(us)", id, actionKey.c_str()));
      close(id, Reason::Dismissed);
    });
  }

  ActivationTokens tokens;
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);

  ~Impl() {
    g_cancellable_cancel(cancellable.get());
    if (follow != 0) {
      g_dbus_connection_signal_unsubscribe(bus.get(), follow);
    }
    if (listObject != 0) {
      g_dbus_connection_unregister_object(bus.get(), listObject);
    }
    if (object != 0) {
      g_dbus_connection_unregister_object(bus.get(), object);
    }
    if (owners != 0) {
      g_dbus_connection_signal_unsubscribe(bus.get(), owners);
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
    workers.erase(id);
    emit("NotificationClosed", g_variant_new("(uu)", id, static_cast<guint32>(reason)));
  }

  void close(std::uint32_t id, Reason reason) {
    if (has(id)) {
      remove(id, reason);
      changed.emit();
    }
  }

  std::uint32_t notify(GVariant* parameters, const char* sender) {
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
    gboolean ongoing = FALSE;
    next.ongoing =
        g_variant_lookup(hints.get(), "x-veyrune-ongoing", "b", &ongoing) && ongoing != FALSE;
    gint32 progress = -1;
    if (g_variant_lookup(hints.get(), "value", "i", &progress)) {
      next.progress = std::clamp(progress, 0, 100);
    }
    const char* kind = nullptr;
    if (g_variant_lookup(hints.get(), "x-veyrune-kind", "&s", &kind)) {
      next.kind = displayText(kind, kKeyBytes);
    }
    // Pairs of a key and its label.
    for (std::size_t i = 0; actions[i] != nullptr && actions[i + 1] != nullptr &&
                            next.actions.size() < kMaximumActions;
         i += 2) {
      // A longer key could not be sent back as it was.
      if (std::string_view(actions[i]).size() <= kKeyBytes) {
        next.actions.push_back({actions[i], displayText(actions[i + 1], kNameBytes)});
      }
    }

    const bool replacing = has(replaces);
    if (replacing) {
      next.id = replaces;
    } else {
      do {
        next.id = ++lastId;
      } while (next.id == 0 || has(next.id));
    }
    const std::uint32_t id = next.id;
    const bool critical = next.critical;
    const bool stays = next.ongoing;
    if (replacing && stays && find(id)->ongoing) {
      *find(id) = std::move(next);  // in place, so that progress moves nothing
    } else {
      if (replacing) {
        list->erase(find(id));
      }
      list->insert(list->begin(), std::move(next));
    }
    timers.erase(id);
    if (stays && sender != nullptr) {
      workers[id] = sender;
    } else {
      workers.erase(id);
    }
    if (const auto timeout = notificationTimeout(expiry, critical); timeout && !stays) {
      timers[id] = loop.after(*timeout, [this, id] { close(id, Reason::Expired); });
    }
    // The oldest ones without work under way make room.
    while (list->size() > kMaximumCount) {
      const auto oldest = std::find_if(list->rbegin(), list->rend(),
                                       [](const Notification& each) { return !each.ongoing; });
      remove(oldest == list->rend() ? list->back().id : oldest->id, Reason::Undefined);
    }
    changed.emit();
    return id;
  }

  // Work under way whose sender has gone will never be ended by it.
  void lose(std::string_view sender) {
    std::vector<std::uint32_t> lost;
    for (const auto& [id, owner] : workers) {
      if (owner == sender) {
        lost.push_back(id);
      }
    }
    for (const std::uint32_t id : lost) {
      close(id, Reason::Undefined);
    }
  }

  static void call(GDBusConnection*, const gchar* caller, const gchar*, const gchar*,
                   const gchar* method, GVariant* parameters, GDBusMethodInvocation* invocation,
                   gpointer self) {
    auto* impl = static_cast<Impl*>(self);
    const std::string_view called = method;
    if (!impl->list) {
      g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.Failed",
                                                 "the service is not running");
    } else if (called == "Notify") {
      const std::uint32_t id = impl->notify(parameters, caller);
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
    impl->owners = g_dbus_connection_signal_subscribe(
        connection, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
        "/org/freedesktop/DBus", nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
           GVariant* parameters, gpointer data) {
          const char* name = nullptr;
          const char* previous = nullptr;
          const char* next = nullptr;
          g_variant_get(parameters, "(&s&s&s)", &name, &previous, &next);
          if (*next == '\0') {
            static_cast<Impl*>(data)->lose(name);
          }
        },
        impl, nullptr);
    static const GDBusInterfaceVTable listMethods{listCall, nullptr, nullptr, {}};
    impl->listObject = g_dbus_connection_register_object(
        connection, kListPath, impl->listNode->interfaces[0], &listMethods, impl, nullptr, nullptr);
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

Notifications::Notifications(foundation::MainLoop& loop, Role role)
    : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  impl->role = role;
  if (role == Role::Application) {
    impl->connectClient();
    return;
  }
  impl->node.reset(g_dbus_node_info_new_for_xml(kInterface, nullptr));
  impl->listNode.reset(g_dbus_node_info_new_for_xml(kListXml, nullptr));
  impl->announce = impl->changed.connect([impl] {
    if (impl->listObject != 0) {
      g_dbus_connection_emit_signal(impl->bus.get(), nullptr, kListPath, kListInterface, "Changed",
                                    nullptr, nullptr);
    }
  });
  impl->name = g_bus_own_name(G_BUS_TYPE_SESSION, kName, G_BUS_NAME_OWNER_FLAGS_NONE,
                              Impl::acquiredBus, Impl::acquiredName, Impl::lostName, impl, nullptr);
}

Notifications::~Notifications() = default;

const std::optional<std::vector<Notification>>& Notifications::list() const { return impl_->list; }
Signal& Notifications::changed() { return impl_->changed; }

void Notifications::dismiss(std::uint32_t id) {
  if (impl_->role == Role::Application) {
    impl_->request("Dismiss", g_variant_new("(u)", id));
    return;
  }
  if (impl_->has(id) && impl_->find(id)->ongoing) {
    return;  // work under way is ended by its controls, not swiped away
  }
  impl_->close(id, Reason::Dismissed);
}

void Notifications::invoke(std::uint32_t id, const std::string& actionKey) {
  if (impl_->role == Role::Application) {
    impl_->request("Invoke", g_variant_new("(us)", id, actionKey.c_str()));
    return;
  }
  impl_->invoke(id, actionKey);
}

void Notifications::setActivationTokens(ActivationTokens tokens) {
  impl_->tokens = std::move(tokens);
}

}  // namespace veyrune::services
