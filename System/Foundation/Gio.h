// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the service implementations share of GIO. Not part of their interfaces.
#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Foundation/Handle.h"
#include "Foundation/Result.h"
#include "Foundation/Completion.h"

namespace veyrune::services {

// Cancels on destruction. A service declares it as its last member, so that its
// pending operations are dropped before anything they use is destroyed.
class Cancellable {
 public:
  Cancellable() : cancellable_(g_cancellable_new()) {}
  Cancellable(const Cancellable&) = delete;
  Cancellable& operator=(const Cancellable&) = delete;
  ~Cancellable() { g_cancellable_cancel(cancellable_.get()); }

  GCancellable* get() const { return cancellable_.get(); }

 private:
  foundation::GObjectPtr<GCancellable> cancellable_;
};

using AsyncDone = std::function<void(GObject*, GAsyncResult*)>;

// The data argument of a GIO-style operation whose callback is finishAsync, which
// calls done unless cancellable was cancelled by then. done may use its owner.
[[nodiscard]] gpointer pendingAsync(GCancellable* cancellable, AsyncDone done);
void finishAsync(GObject* source, GAsyncResult* result, gpointer pending);

// Delivers an outcome that is already known, from the loop rather than the caller.
void complete(GCancellable* cancellable, Completion done, foundation::Result<void> outcome);

// The message of a GError, without the D-Bus error name.
foundation::Error busError(std::string source, foundation::GErrorPtr error);

struct MethodCall {
  const char* name;
  const char* path;
  const char* interface;
  const char* method;
  GVariant* parameters = nullptr;  // floating, taken over
  GDBusCallFlags flags = G_DBUS_CALL_FLAGS_NONE;
};
using Reply = std::function<void(foundation::Result<foundation::GVariantPtr>)>;
void callMethod(GDBusConnection* bus, const MethodCall& call, GCancellable* cancellable,
                Reply done);

// Passes the connection of a bus to done.
using Connected = std::function<void(foundation::Result<foundation::GObjectPtr<GDBusConnection>>)>;
void connectBus(GBusType type, GCancellable* cancellable, Connected done);

// Watches a bus name: appeared when a service owns it, vanished when none does,
// also at the start. This is how a service notices a restart.
class NameWatch {
 public:
  NameWatch(GBusType type, const char* name, std::function<void(GDBusConnection*)> appeared,
            std::function<void()> vanished,
            GBusNameWatcherFlags flags = G_BUS_NAME_WATCHER_FLAGS_NONE);
  NameWatch(const NameWatch&) = delete;
  NameWatch& operator=(const NameWatch&) = delete;
  ~NameWatch();

 private:
  static void onAppeared(GDBusConnection* bus, const gchar* name, const gchar* owner,
                         gpointer self);
  static void onVanished(GDBusConnection* bus, const gchar* name, gpointer self);

  std::function<void(GDBusConnection*)> appeared_;
  std::function<void()> vanished_;
  guint id_ = 0;
};

// Runs work, which must not touch the owner, on a worker thread and passes its
// result to done on the loop's thread.
template <typename T>
void runInThread(GCancellable* cancellable, std::function<T()> work, std::function<void(T&)> done) {
  const foundation::GObjectPtr<GTask> task(g_task_new(
      nullptr, cancellable, finishAsync,
      pendingAsync(cancellable, [done = std::move(done)](GObject*, GAsyncResult* result) {
        const std::unique_ptr<T> value(
            static_cast<T*>(g_task_propagate_pointer(G_TASK(result), nullptr)));
        if (value) {
          done(*value);
        }
      })));
  g_task_set_task_data(task.get(), new std::function<T()>(std::move(work)),
                       [](gpointer data) { delete static_cast<std::function<T()>*>(data); });
  g_task_run_in_thread(task.get(), [](GTask* running, gpointer, gpointer data, GCancellable*) {
    auto value = std::make_unique<T>((*static_cast<std::function<T()>*>(data))());
    g_task_return_pointer(running, value.release(),
                          [](gpointer result) { delete static_cast<T*>(result); });
  });
}

// Signal handlers that call Method on the object passed as user data, named after
// the number of arguments that follow the emitter.
template <typename T, void (T::*Method)()>
void onSignal0(gpointer, gpointer self) {
  (static_cast<T*>(self)->*Method)();
}
template <typename T, void (T::*Method)()>
void onSignal1(gpointer, gpointer, gpointer self) {
  (static_cast<T*>(self)->*Method)();
}
template <typename T, void (T::*Method)()>
void onSignal2(gpointer, gpointer, gpointer, gpointer self) {
  (static_cast<T*>(self)->*Method)();
}
template <typename T, void (T::*Method)()>
void onSignal3(gpointer, gpointer, gpointer, gpointer, gpointer self) {
  (static_cast<T*>(self)->*Method)();
}
template <typename T, void (T::*Method)()>
void onSignal4(gpointer, gpointer, gpointer, gpointer, gpointer, gpointer self) {
  (static_cast<T*>(self)->*Method)();
}

}  // namespace veyrune::services
