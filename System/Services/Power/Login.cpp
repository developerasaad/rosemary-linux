// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Power/Login.h"

#include <gio/gunixfdlist.h>
#include <unistd.h>

#include <cstdlib>

#include "Foundation/UniqueFd.h"
#include "Foundation/Gio.h"

namespace veyrune::services {
namespace {

constexpr const char* kName = "org.freedesktop.login1";
constexpr const char* kPath = "/org/freedesktop/login1";
constexpr const char* kManager = "org.freedesktop.login1.Manager";
constexpr const char* kSession = "org.freedesktop.login1.Session";
// logind resolves this to the caller's session, or the user's graphical one.
constexpr const char* kOwnSession = "/org/freedesktop/login1/session/auto";

using Answer = foundation::Result<foundation::GVariantPtr>;

}  // namespace

struct Login::Impl {
  std::string requested;  // the session id given to the constructor
  std::string path = kOwnSession;
  std::optional<LoginState> state;
  LoginState next;
  Signal changed;
  Signal lockRequested;
  Signal sleepRequested;
  foundation::GObjectPtr<GDBusConnection> bus;
  guint lockSubscription = 0;
  guint sleepSubscription = 0;
  bool delaying = false;           // delaySleep() was called
  bool takingDelay = false;        // the inhibitor is being asked for
  foundation::UniqueFd inhibitor;  // logind waits while it is open
  int pending = 0;
  std::unique_ptr<Cancellable> queries;  // of the running logind
  std::unique_ptr<NameWatch> watch;
  Cancellable cancellable;

  ~Impl() {
    unsubscribe();
    unsubscribeSleep();
  }

  void unsubscribeSleep() {
    if (sleepSubscription != 0) {
      g_dbus_connection_signal_unsubscribe(bus.get(), sleepSubscription);
      sleepSubscription = 0;
    }
  }

  void watchSleep() {
    unsubscribeSleep();
    sleepSubscription = g_dbus_connection_signal_subscribe(
        bus.get(), kName, kManager, "PrepareForSleep", kPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
           GVariant* parameters, gpointer data) {
          Impl* self = static_cast<Impl*>(data);
          if (!g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)"))) {
            return;
          }
          gboolean starting = FALSE;
          g_variant_get(parameters, "(b)", &starting);
          if (starting) {
            self->sleepRequested.emit();
          } else {
            self->takeDelay();
          }
        },
        this, nullptr);
    takeDelay();
  }

  void takeDelay() {
    if (inhibitor || takingDelay) {
      return;
    }
    takingDelay = true;
    g_dbus_connection_call_with_unix_fd_list(
        bus.get(), kName, kPath, kManager, "Inhibit",
        g_variant_new("(ssss)", "sleep", "Veyrune", "Lock the screen before sleep", "delay"),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, queries->get(), finishAsync,
        pendingAsync(queries->get(), [this](GObject* object, GAsyncResult* result) {
          takingDelay = false;
          GError* error = nullptr;
          GUnixFDList* list = nullptr;
          const foundation::GVariantPtr reply(g_dbus_connection_call_with_unix_fd_list_finish(
              G_DBUS_CONNECTION(object), &list, result, &error));
          const foundation::GObjectPtr<GUnixFDList> fds(list);
          if (reply && fds) {
            gint32 index = 0;
            g_variant_get(reply.get(), "(h)", &index);
            inhibitor.reset(g_unix_fd_list_get(fds.get(), index, &error));
          }
          if (!inhibitor) {
            const foundation::GErrorPtr owned(error);
            g_warning("login: cannot delay sleep: %s", owned ? owned->message : "no descriptor");
          } else {
            g_clear_error(&error);
          }
        }));
  }

  void unsubscribe() {
    if (lockSubscription != 0) {
      g_dbus_connection_signal_unsubscribe(bus.get(), lockSubscription);
      lockSubscription = 0;
    }
  }

  void publish(std::optional<LoginState> value) {
    if (value != state) {
      state = std::move(value);
      changed.emit();
    }
  }

  void answered() {
    if (--pending == 0) {
      publish(next);
    }
  }

  void appeared(GDBusConnection* connection) {
    bus.reset(static_cast<GDBusConnection*>(g_object_ref(connection)));
    queries = std::make_unique<Cancellable>();
    next = {};
    takingDelay = false;
    if (delaying) {
      watchSleep();
    }
    pending = 4;
    can("CanPowerOff", &LoginState::canPowerOff);
    can("CanReboot", &LoginState::canRestart);
    can("CanSuspend", &LoginState::canSuspend);
    if (requested.empty()) {
      findDisplaySession();
    } else {
      findSession(requested);
    }
  }

  void vanished() {
    unsubscribe();
    unsubscribeSleep();
    inhibitor.reset();
    queries.reset();
    path = kOwnSession;
    publish(std::nullopt);
  }

  void can(const char* method, bool LoginState::* field) {
    callMethod(bus.get(), {kName, kPath, kManager, method}, queries->get(),
               [this, field](const Answer& reply) {
                 if (reply && g_variant_is_of_type(reply.value().get(), G_VARIANT_TYPE("(s)"))) {
                   const char* answer = nullptr;
                   g_variant_get(reply.value().get(), "(&s)", &answer);
                   // "challenge" means after authentication, which polkit asks for.
                   next.*field = g_str_equal(answer, "yes") || g_str_equal(answer, "challenge");
                 }
                 answered();
               });
  }

  void findDisplaySession() {
    callMethod(bus.get(), {kName, kPath, kManager, "GetUser", g_variant_new("(u)", getuid())},
               queries->get(), [this](const Answer& user) {
                 if (!user || !g_variant_is_of_type(user.value().get(), G_VARIANT_TYPE("(o)"))) {
                   answered();
                   return;
                 }
                 const char* object = nullptr;
                 g_variant_get(user.value().get(), "(&o)", &object);
                 callMethod(bus.get(),
                            {kName, object, "org.freedesktop.DBus.Properties", "Get",
                             g_variant_new("(ss)", "org.freedesktop.login1.User", "Display")},
                            queries->get(), [this](const Answer& display) {
                              if (display && g_variant_is_of_type(display.value().get(),
                                                                  G_VARIANT_TYPE("(v)"))) {
                                GVariant* raw = nullptr;
                                g_variant_get(display.value().get(), "(v)", &raw);
                                const foundation::GVariantPtr value(raw);
                                if (g_variant_is_of_type(value.get(), G_VARIANT_TYPE("(so)"))) {
                                  const char* id = nullptr;
                                  const char* session = nullptr;
                                  g_variant_get(value.get(), "(&s&o)", &id, &session);
                                  if (*id != '\0') {
                                    use(id, session);
                                  }
                                }
                              }
                              answered();
                            });
               });
  }

  void findSession(const std::string& id) {
    callMethod(bus.get(), {kName, kPath, kManager, "GetSession", g_variant_new("(s)", id.c_str())},
               queries->get(), [this, id](const Answer& reply) {
                 if (reply && g_variant_is_of_type(reply.value().get(), G_VARIANT_TYPE("(o)"))) {
                   const char* session = nullptr;
                   g_variant_get(reply.value().get(), "(&o)", &session);
                   use(id, session);
                 }
                 answered();
               });
  }

  // Signals come from the session's own path, not from the "auto" alias.
  void use(const std::string& id, const std::string& session) {
    next.session = id;
    path = session;
    unsubscribe();
    lockSubscription = g_dbus_connection_signal_subscribe(
        bus.get(), kName, kSession, "Lock", path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*, GVariant*,
           gpointer self) { static_cast<Impl*>(self)->lockRequested.emit(); },
        this, nullptr);
  }

  void act(const char* object, const char* interface, const char* method, GVariant* parameters,
           Completion done) {
    if (!state) {
      // Takes over and drops the floating parameters.
      if (parameters != nullptr) {
        g_variant_unref(g_variant_ref_sink(parameters));
      }
      complete(cancellable.get(), std::move(done),
               foundation::Error{"login", "logind is not running"});
      return;
    }
    callMethod(
        bus.get(),
        {kName, object, interface, method, parameters,
         G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION},
        cancellable.get(), [this, done = std::move(done)](const Answer& reply) {
          if (!reply) {
            changed.emit();
          }
          if (done) {
            done(reply ? foundation::Result<void>() : foundation::Result<void>(reply.error()));
          }
        });
  }
};

Login::Login(std::string session) : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  if (session.empty()) {
    if (const char* id = std::getenv("XDG_SESSION_ID")) {
      session = id;
    }
  }
  impl->requested = std::move(session);
  impl->watch = std::make_unique<NameWatch>(
      G_BUS_TYPE_SYSTEM, kName, [impl](GDBusConnection* bus) { impl->appeared(bus); },
      [impl] { impl->vanished(); });
}

Login::~Login() = default;

const std::optional<LoginState>& Login::state() const { return impl_->state; }

Signal& Login::changed() { return impl_->changed; }

Signal& Login::lockRequested() { return impl_->lockRequested; }

void Login::delaySleep() {
  impl_->delaying = true;
  if (impl_->queries) {
    impl_->watchSleep();
  }
}

Signal& Login::sleepRequested() { return impl_->sleepRequested; }

void Login::releaseSleepDelay() { impl_->inhibitor.reset(); }

void Login::lock(Completion done) {
  impl_->act(impl_->path.c_str(), kSession, "Lock", nullptr, std::move(done));
}

void Login::powerOff(Completion done) {
  impl_->act(kPath, kManager, "PowerOff", g_variant_new("(b)", TRUE), std::move(done));
}

void Login::suspend(Completion done) {
  impl_->act(kPath, kManager, "Suspend", g_variant_new("(b)", TRUE), std::move(done));
}

void Login::restart(Completion done) {
  impl_->act(kPath, kManager, "Reboot", g_variant_new("(b)", TRUE), std::move(done));
}

}  // namespace veyrune::services
