// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Foundation/Gio.h"

namespace veyrune::services {
namespace {

struct Pending {
  foundation::GObjectPtr<GCancellable> cancellable;
  AsyncDone done;
};

}  // namespace

gpointer pendingAsync(GCancellable* cancellable, AsyncDone done) {
  auto pending = std::make_unique<Pending>();
  if (cancellable != nullptr) {
    pending->cancellable.reset(static_cast<GCancellable*>(g_object_ref(cancellable)));
  }
  pending->done = std::move(done);
  return pending.release();
}

void finishAsync(GObject* source, GAsyncResult* result, gpointer data) {
  const std::unique_ptr<Pending> pending(static_cast<Pending*>(data));
  if (!g_cancellable_is_cancelled(pending->cancellable.get())) {
    pending->done(source, result);
  }
}

void complete(GCancellable* cancellable, Completion done, foundation::Result<void> outcome) {
  if (!done) {
    return;
  }
  // A task returns from an idle source of the current main context.
  const foundation::GObjectPtr<GTask> task(
      g_task_new(nullptr, cancellable, finishAsync,
                 pendingAsync(cancellable, [done = std::move(done), outcome = std::move(outcome)](
                                               GObject*, GAsyncResult*) { done(outcome); })));
  g_task_return_boolean(task.get(), TRUE);
}

foundation::Error busError(std::string source, foundation::GErrorPtr error) {
  if (error) {
    g_dbus_error_strip_remote_error(error.get());
  }
  return foundation::toError(std::move(source), std::move(error));
}

void callMethod(GDBusConnection* bus, const MethodCall& call, GCancellable* cancellable,
                Reply done) {
  g_dbus_connection_call(
      bus, call.name, call.path, call.interface, call.method, call.parameters, nullptr, call.flags,
      -1, cancellable, finishAsync,
      pendingAsync(cancellable, [done = std::move(done), source = std::string(call.method)](
                                    GObject* object, GAsyncResult* result) {
        GError* error = nullptr;
        foundation::GVariantPtr reply(
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, &error));
        if (!done) {
          g_clear_error(&error);
        } else if (reply) {
          done(std::move(reply));
        } else {
          done(busError(source, foundation::GErrorPtr(error)));
        }
      }));
}

void connectBus(GBusType type, GCancellable* cancellable, Connected done) {
  g_bus_get(type, cancellable, finishAsync,
            pendingAsync(cancellable, [done = std::move(done)](GObject*, GAsyncResult* result) {
              GError* error = nullptr;
              foundation::GObjectPtr<GDBusConnection> bus(g_bus_get_finish(result, &error));
              if (bus) {
                done(std::move(bus));
              } else {
                done(busError("D-Bus", foundation::GErrorPtr(error)));
              }
            }));
}

NameWatch::NameWatch(GBusType type, const char* name,
                     std::function<void(GDBusConnection*)> appeared, std::function<void()> vanished,
                     GBusNameWatcherFlags flags)
    : appeared_(std::move(appeared)),
      vanished_(std::move(vanished)),
      id_(g_bus_watch_name(type, name, flags, onAppeared, onVanished, this, nullptr)) {}

NameWatch::~NameWatch() { g_bus_unwatch_name(id_); }

void NameWatch::onAppeared(GDBusConnection* bus, const gchar*, const gchar*, gpointer self) {
  static_cast<NameWatch*>(self)->appeared_(bus);
}

void NameWatch::onVanished(GDBusConnection*, const gchar*, gpointer self) {
  static_cast<NameWatch*>(self)->vanished_();
}

}  // namespace veyrune::services
