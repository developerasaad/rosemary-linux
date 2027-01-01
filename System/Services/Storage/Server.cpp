// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Server.h"

#include <algorithm>
#include <string_view>

#include "Services/Storage/Wire.h"

namespace veyrune::services {
namespace {

constexpr const char* kNotifications = "org.freedesktop.Notifications";
constexpr const char* kNotificationsPath = "/org/freedesktop/Notifications";
constexpr auto kAnnounceDelay = std::chrono::milliseconds(150);
// A batch shorter than this needs no word that it is over.
constexpr auto kShortBatch = std::chrono::seconds(2);
constexpr const char* kPauseAll = "pause-all";
constexpr const char* kResumeAll = "resume-all";
constexpr const char* kCancelAll = "cancel-all";

std::string counted(std::size_t count, const char* one, const char* many) {
  return std::to_string(count) + " " + (count == 1 ? one : many);
}

const char* verb(OperationType type) {
  switch (type) {
    case OperationType::Move:
      return "Moving";
    case OperationType::Delete:
    case OperationType::EmptyTrash:
      return "Deleting";
    case OperationType::Restore:
      return "Restoring";
    default:
      return "Copying";
  }
}

bool active(const OperationInfo& operation) {
  return isTransfer(operation.type) && !isFinished(operation.state);
}

}  // namespace

std::optional<TransferNotice> transferNotice(const std::vector<OperationInfo>& operations) {
  std::size_t count = 0;
  std::size_t paused = 0;
  std::size_t waiting = 0;
  std::uint64_t done = 0;
  std::uint64_t total = 0;
  bool unknown = false;
  const OperationInfo* first = nullptr;
  TransferNotice notice;
  for (const OperationInfo& operation : operations) {
    if (!active(operation)) {
      continue;
    }
    first = first ? first : &operation;
    ++count;
    paused += operation.state == OperationState::Paused ? 1U : 0U;
    waiting += operation.state == OperationState::AwaitingDecision ? 1U : 0U;
    notice.canPause = notice.canPause || canPause(operation);
    notice.canResume = notice.canResume || canResume(operation);
    if (operation.bytesTotal > 0) {
      done += std::min(operation.bytesDone, operation.bytesTotal);
      total += operation.bytesTotal;
    } else {
      unknown = true;
    }
  }
  if (count == 0) {
    return std::nullopt;
  }
  notice.summary =
      count == 1 ? std::string(verb(first->type)) + " " +
                       counted(std::max<std::uint32_t>(first->sourceCount, 1), "item", "items")
                 : counted(count, "file transfer", "file transfers");
  if (total > 0 && !unknown) {
    notice.percent = static_cast<int>(std::min<std::uint64_t>(done * 100 / total, 99));
  }
  std::string body;
  const auto add = [&body](const std::string& part) {
    body += body.empty() ? part : " \u00B7 " + part;
  };
  if (notice.percent >= 0) {
    add(std::to_string(notice.percent) + "%");
  }
  if (paused > 0) {
    add(paused == count ? "Paused" : std::to_string(paused) + " paused");
  }
  if (waiting > 0) {
    add(waiting == 1 ? "Needs your decision" : std::to_string(waiting) + " need decisions");
  }
  notice.body = body.empty() ? "Preparing\u2026" : body;
  return notice;
}

struct OperationServer::Bus {
  explicit Bus(OperationServer& owner) : server(owner) {}
  ~Bus() {
    watch.reset();
    if (connection) {
      for (const guint subscription : {invokedSignal, closedSignal}) {
        if (subscription != 0) {
          g_dbus_connection_signal_unsubscribe(connection.get(), subscription);
        }
      }
      if (object != 0) {
        g_dbus_connection_unregister_object(connection.get(), object);
      }
    }
    if (name != 0) {
      g_bus_unown_name(name);
    }
  }

  OperationServer& server;
  foundation::Handle<GDBusNodeInfo, g_dbus_node_info_unref> node{
      g_dbus_node_info_new_for_xml(wire::kIntrospection, nullptr)};
  foundation::GObjectPtr<GDBusConnection> connection;
  guint name = 0;
  guint object = 0;
  guint invokedSignal = 0;
  guint closedSignal = 0;
  std::unique_ptr<NameWatch> watch;

  static void call(GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar* method,
                   GVariant* parameters, GDBusMethodInvocation* invocation, gpointer data) {
    static_cast<Bus*>(data)->handle(method, parameters, invocation);
  }

  void handle(std::string_view method, GVariant* parameters, GDBusMethodInvocation* invocation) {
    const auto refuse = [invocation](const char* why) {
      g_dbus_method_invocation_return_dbus_error(invocation, "org.veyrune.FileOperations1.Error",
                                                 why);
    };
    Scheduler& scheduler = server.scheduler_;
    if (method == "Start") {
      std::optional<OperationRequest> request = wire::unpackRequest(parameters);
      if (!request) {
        refuse("Not a file operation.");
        return;
      }
      const bool transfer = isTransfer(request->type);
      const foundation::Result<std::uint64_t> id = scheduler.start(std::move(*request));
      if (!id) {
        refuse(id.error().message.c_str());
        return;
      }
      // One that ends before it is first announced is summed up all the same.
      if (transfer) {
        server.follow(id.value());
      }
      g_dbus_method_invocation_return_value(invocation,
                                            g_variant_new("(t)", static_cast<guint64>(id.value())));
      return;
    }
    if (method == "List") {
      GVariantBuilder all;
      g_variant_builder_init(&all, G_VARIANT_TYPE("aa{sv}"));
      for (const OperationInfo& operation : scheduler.list()) {
        g_variant_builder_add_value(&all, wire::pack(operation));
      }
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(aa{sv})", &all));
      return;
    }
    guint64 id = 0;
    guint32 serial = 0;
    const char* text = nullptr;
    gboolean all = FALSE;
    if (method == "Act") {
      g_variant_get(parameters, "(t&s)", &id, &text);
      const std::optional<OperationAction> action = operationAction(text);
      if (!action) {
        refuse("Not an action.");
        return;
      }
      scheduler.act(id, *action);
    } else if (method == "ActAll") {
      g_variant_get(parameters, "(&s)", &text);
      const std::optional<OperationAction> action = operationAction(text);
      if (!action) {
        refuse("Not an action.");
        return;
      }
      scheduler.actAll(*action);
    } else {  // Resolve
      g_variant_get(parameters, "(tu&sb)", &id, &serial, &text, &all);
      const std::optional<ConflictChoice> choice = conflictChoice(text);
      if (!choice) {
        refuse("Not a choice.");
        return;
      }
      scheduler.resolve(id, serial, *choice, all != FALSE);
    }
    g_dbus_method_invocation_return_value(invocation, nullptr);
  }

  static void acquired(GDBusConnection* bus, const gchar*, gpointer data) {
    auto* self = static_cast<Bus*>(data);
    self->connection.reset(static_cast<GDBusConnection*>(g_object_ref(bus)));
    static const GDBusInterfaceVTable methods{call, nullptr, nullptr, {}};
    self->object = g_dbus_connection_register_object(bus, wire::kPath, self->node->interfaces[0],
                                                     &methods, self, nullptr, nullptr);
    self->invokedSignal = g_dbus_connection_signal_subscribe(
        bus, kNotifications, kNotifications, "ActionInvoked", kNotificationsPath, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
           GVariant* parameters, gpointer user) {
          guint32 id = 0;
          const char* action = nullptr;
          g_variant_get(parameters, "(u&s)", &id, &action);
          static_cast<Bus*>(user)->server.invoked(id, action);
        },
        self, nullptr);
    self->closedSignal = g_dbus_connection_signal_subscribe(
        bus, kNotifications, kNotifications, "NotificationClosed", kNotificationsPath, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
           GVariant* parameters, gpointer user) {
          guint32 id = 0;
          guint32 reason = 0;
          g_variant_get(parameters, "(uu)", &id, &reason);
          OperationServer& owner = static_cast<Bus*>(user)->server;
          if (id == owner.transferId_) {
            owner.transferId_ = 0;
            owner.shown_.reset();
          }
        },
        self, nullptr);
    // A new notification server, as after the interface restarts, is told anew.
    self->watch = std::make_unique<NameWatch>(
        G_BUS_TYPE_SESSION, kNotifications, [self](GDBusConnection*) { self->server.changed(); },
        [self] {
          self->server.transferId_ = 0;
          self->server.shown_.reset();
          self->server.conflicts_.clear();
        });
  }
};

OperationServer::OperationServer(foundation::MainLoop& loop, Scheduler& scheduler,
                                 std::function<void()> ready, std::function<void()> lost)
    : loop_(loop), scheduler_(scheduler), ready_(std::move(ready)), lost_(std::move(lost)) {
  bus_ = std::make_unique<Bus>(*this);
  bus_->name = g_bus_own_name(
      G_BUS_TYPE_SESSION, wire::kName, G_BUS_NAME_OWNER_FLAGS_NONE, &Bus::acquired,
      [](GDBusConnection*, const gchar*, gpointer data) {
        if (const auto& ready = static_cast<Bus*>(data)->server.ready_) {
          ready();
        }
      },
      [](GDBusConnection*, const gchar*, gpointer data) {
        if (const auto& lost = static_cast<Bus*>(data)->server.lost_) {
          lost();
        }
      },
      bus_.get(), nullptr);
}

OperationServer::~OperationServer() { bus_.reset(); }

void OperationServer::changed() {
  if (!pending_) {
    pending_ = loop_.after(kAnnounceDelay, [this] {
      pending_.reset();
      announce();
    });
  }
}

void OperationServer::announce() {
  if (!bus_->connection) {
    return;
  }
  g_dbus_connection_emit_signal(bus_->connection.get(), nullptr, wire::kPath, wire::kInterface,
                                "Changed", nullptr, nullptr);
  const std::vector<OperationInfo> operations = scheduler_.list();
  showConflicts(operations);
  showTransfers(operations);
}

void OperationServer::follow(std::uint64_t id) {
  if (batch_.empty()) {
    batchStart_ = std::chrono::steady_clock::now();
  }
  batch_.insert(id);
}

void OperationServer::showTransfers(const std::vector<OperationInfo>& operations) {
  const std::optional<TransferNotice> notice = transferNotice(operations);
  for (const OperationInfo& operation : operations) {
    if (active(operation)) {
      follow(operation.id);
    }
  }
  if (!notice) {
    if (transferId_ != 0) {
      closeNotification(transferId_);
      transferId_ = 0;
      shown_.reset();
    }
    summarize(operations);
    return;
  }
  if (notice == shown_ || sending_) {
    return;
  }
  std::vector<std::pair<std::string, std::string>> actions;
  if (notice->canPause) {
    actions.emplace_back(kPauseAll, "Pause all");
  }
  if (notice->canResume) {
    actions.emplace_back(kResumeAll, "Resume all");
  }
  actions.emplace_back(kCancelAll, "Cancel all");
  sending_ = true;
  shown_ = notice;
  notify(transferId_, notice->summary, notice->body, actions, "file-operations", notice->percent,
         true, [this](std::uint32_t id) {
           sending_ = false;
           transferId_ = id;
           changed();
         });
}

void OperationServer::showConflicts(const std::vector<OperationInfo>& operations) {
  std::set<std::pair<std::uint64_t, std::uint32_t>> asking;
  for (const OperationInfo& operation : operations) {
    if (operation.state == OperationState::AwaitingDecision && operation.conflict) {
      const auto key = std::make_pair(operation.id, operation.conflict->serial);
      asking.insert(key);
      if (!conflicts_.contains(key)) {
        conflicts_[key] = 0;
        notify(0, "A file needs your decision",
               "Something with the same name is already at the destination.",
               {{"default", "Choose"}}, "file-conflict", -1, false, [this, key](std::uint32_t id) {
                 if (const auto found = conflicts_.find(key); found != conflicts_.end()) {
                   found->second = id;
                 } else {
                   closeNotification(id);
                 }
               });
      }
    }
  }
  for (auto it = conflicts_.begin(); it != conflicts_.end();) {
    if (asking.contains(it->first)) {
      ++it;
    } else {
      if (it->second != 0) {
        closeNotification(it->second);
      }
      it = conflicts_.erase(it);
    }
  }
}

void OperationServer::summarize(const std::vector<OperationInfo>& operations) {
  if (batch_.empty()) {
    return;
  }
  std::size_t completed = 0;
  std::size_t failed = 0;
  for (const OperationInfo& operation : operations) {
    if (batch_.contains(operation.id)) {
      completed += operation.state == OperationState::Completed ? 1U : 0U;
      failed += operation.state == OperationState::Failed ? 1U : 0U;
    }
  }
  const bool long_ = std::chrono::steady_clock::now() - batchStart_ >= kShortBatch;
  batch_.clear();
  if (failed > 0) {
    notify(0, counted(failed, "file operation failed", "file operations failed"),
           completed > 0 ? counted(completed, "other finished", "others finished")
                         : std::string("Tap for details."),
           {}, "file-result", -1, false, {});
  } else if (completed > 0 && long_) {
    notify(0, completed == 1 ? "File transfer complete" : "File transfers complete", {}, {},
           "file-result", -1, false, {});
  }
}

void OperationServer::notify(std::uint32_t replaces, const std::string& summary,
                             const std::string& body,
                             const std::vector<std::pair<std::string, std::string>>& actions,
                             const char* kind, int percent, bool ongoing,
                             std::function<void(std::uint32_t)> sent) {
  GVariantBuilder list;
  g_variant_builder_init(&list, G_VARIANT_TYPE_STRING_ARRAY);
  for (const auto& [key, label] : actions) {
    g_variant_builder_add(&list, "s", key.c_str());
    g_variant_builder_add(&list, "s", label.c_str());
  }
  GVariantBuilder hints;
  g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&hints, "{sv}", "desktop-entry", g_variant_new_string("org.veyrune.Files"));
  g_variant_builder_add(&hints, "{sv}", "x-veyrune-kind", g_variant_new_string(kind));
  g_variant_builder_add(&hints, "{sv}", "x-veyrune-ongoing", g_variant_new_boolean(ongoing));
  if (percent >= 0) {
    g_variant_builder_add(&hints, "{sv}", "value", g_variant_new_int32(percent));
  }
  callMethod(
      bus_->connection.get(),
      {kNotifications, kNotificationsPath, kNotifications, "Notify",
       // The icon name of Files' desktop entry.
       g_variant_new("(susssasa{sv}i)", "Files", replaces, "system-file-manager", summary.c_str(),
                     body.c_str(), &list, &hints, -1)},
      cancellable_.get(),
      [this, sent = std::move(sent)](const foundation::Result<foundation::GVariantPtr>& reply) {
        guint32 id = 0;
        if (reply) {
          g_variant_get(reply.value().get(), "(u)", &id);
        } else {
          // No server now: the watch tells when there is one again.
          sending_ = false;
          shown_.reset();
        }
        if (reply && sent) {
          sent(id);
        }
      });
}

void OperationServer::closeNotification(std::uint32_t id) {
  callMethod(bus_->connection.get(),
             {kNotifications, kNotificationsPath, kNotifications, "CloseNotification",
              g_variant_new("(u)", id)},
             cancellable_.get(), {});
}

void OperationServer::invoked(std::uint32_t id, const std::string& action) {
  if (id == 0 || id != transferId_) {
    return;
  }
  if (action == kPauseAll) {
    scheduler_.actAll(OperationAction::Pause);
  } else if (action == kResumeAll) {
    scheduler_.actAll(OperationAction::Resume);
  } else if (action == kCancelAll) {
    scheduler_.actAll(OperationAction::Cancel);
  }
}

}  // namespace veyrune::services
