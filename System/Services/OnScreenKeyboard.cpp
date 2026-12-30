// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/OnScreenKeyboard.h"

#include "Foundation/SignalConnection.h"
#include "Services/Gio.h"

namespace veyrune::services {

struct OnScreenKeyboard::Impl {
  std::optional<OnScreenKeyboardState> state;
  Signal changed;
  foundation::GObjectPtr<GDBusProxy> proxy;
  foundation::SignalConnection properties;
  foundation::SignalConnection owner;
  Cancellable cancellable;

  void update() {
    std::optional<OnScreenKeyboardState> next;
    const foundation::GCharPtr service(g_dbus_proxy_get_name_owner(proxy.get()));
    if (service) {
      const foundation::GVariantPtr visible(
          g_dbus_proxy_get_cached_property(proxy.get(), "Visible"));
      next = OnScreenKeyboardState{visible &&
                                   g_variant_is_of_type(visible.get(), G_VARIANT_TYPE_BOOLEAN) &&
                                   g_variant_get_boolean(visible.get())};
    }
    if (next != state) {
      state = next;
      changed.emit();
    }
  }
};

OnScreenKeyboard::OnScreenKeyboard() : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  g_dbus_proxy_new_for_bus(
      G_BUS_TYPE_SESSION, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START, nullptr, "sm.puri.OSK0",
      "/sm/puri/OSK0", "sm.puri.OSK0", impl->cancellable.get(), finishAsync,
      pendingAsync(impl->cancellable.get(), [impl](GObject*, GAsyncResult* result) {
        GError* error = nullptr;
        impl->proxy.reset(g_dbus_proxy_new_for_bus_finish(result, &error));
        if (!impl->proxy) {
          g_warning("%s", busError("keyboard", foundation::GErrorPtr(error)).describe().c_str());
          return;
        }
        impl->properties =
            foundation::SignalConnection(impl->proxy.get(), "g-properties-changed",
                                         G_CALLBACK((onSignal2<Impl, &Impl::update>)), impl);
        impl->owner =
            foundation::SignalConnection(impl->proxy.get(), "notify::g-name-owner",
                                         G_CALLBACK((onSignal1<Impl, &Impl::update>)), impl);
        impl->update();
      }));
}

OnScreenKeyboard::~OnScreenKeyboard() = default;

const std::optional<OnScreenKeyboardState>& OnScreenKeyboard::state() const { return impl_->state; }

Signal& OnScreenKeyboard::changed() { return impl_->changed; }

void OnScreenKeyboard::setVisible(bool visible, Completion done) {
  Impl* impl = impl_.get();
  if (!impl->state) {
    complete(impl->cancellable.get(), std::move(done),
             foundation::Error{"keyboard", "no on-screen keyboard is running"});
    return;
  }
  callMethod(
      g_dbus_proxy_get_connection(impl->proxy.get()),
      {"sm.puri.OSK0", "/sm/puri/OSK0", "sm.puri.OSK0", "SetVisible",
       g_variant_new("(b)", static_cast<gboolean>(visible))},
      impl->cancellable.get(),
      [impl, done = std::move(done)](const foundation::Result<foundation::GVariantPtr>& reply) {
        if (!reply) {
          impl->changed.emit();
        }
        if (done) {
          done(reply ? foundation::Result<void>() : foundation::Result<void>(reply.error()));
        }
      });
}

}  // namespace veyrune::services
