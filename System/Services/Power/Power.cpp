// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// UPower is read over D-Bus: upower-glib can only fetch its display device with a
// synchronous call.
#include "Services/Power/Power.h"

#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"

namespace veyrune::services {
namespace {

constexpr const char* kName = "org.freedesktop.UPower";
// org.freedesktop.UPower.Device, Type.
constexpr guint32 kBatteryType = 2;

}  // namespace

struct Power::Impl {
  std::optional<PowerState> state;
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::GObjectPtr<GDBusProxy> proxy;
  foundation::SignalConnection properties;
  std::unique_ptr<Cancellable> queries;  // of the running UPower
  std::unique_ptr<NameWatch> watch;

  foundation::GVariantPtr property(const char* name, const GVariantType* type) const {
    foundation::GVariantPtr value(g_dbus_proxy_get_cached_property(proxy.get(), name));
    if (value && !g_variant_is_of_type(value.get(), type)) {
      value.reset();
    }
    return value;
  }

  std::optional<PowerState> read() const {
    const auto type = property("Type", G_VARIANT_TYPE_UINT32);
    const auto present = property("IsPresent", G_VARIANT_TYPE_BOOLEAN);
    const auto percentage = property("Percentage", G_VARIANT_TYPE_DOUBLE);
    const auto charge = property("State", G_VARIANT_TYPE_UINT32);
    if (!type || !present || !percentage || !charge) {
      return std::nullopt;
    }
    PowerState next;
    if (g_variant_get_uint32(type.get()) == kBatteryType && g_variant_get_boolean(present.get())) {
      next.battery = BatteryState{batteryPercent(g_variant_get_double(percentage.get())),
                                  chargeState(g_variant_get_uint32(charge.get()))};
    }
    return next;
  }

  void update() {
    const auto next = read();
    if (next != state) {
      state = next;
      changed.emit();
    }
  }

  // Asks a newly started UPower for its display device, then follows it.
  void appeared(GDBusConnection* bus) {
    queries = std::make_unique<Cancellable>();
    callMethod(bus, {kName, "/org/freedesktop/UPower", kName, "GetDisplayDevice"}, queries->get(),
               [this](const foundation::Result<foundation::GVariantPtr>& reply) {
                 if (!reply || !g_variant_is_of_type(reply.value().get(), G_VARIANT_TYPE("(o)"))) {
                   g_warning("power: UPower has no display device");
                   settle();
                   return;
                 }
                 const char* path = nullptr;
                 g_variant_get(reply.value().get(), "(&o)", &path);
                 follow(path);
               });
  }

  void follow(const char* path) {
    g_dbus_proxy_new_for_bus(
        G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, nullptr, kName, path,
        "org.freedesktop.UPower.Device", queries->get(), finishAsync,
        pendingAsync(queries->get(), [this](GObject*, GAsyncResult* result) {
          GError* error = nullptr;
          proxy.reset(g_dbus_proxy_new_for_bus_finish(result, &error));
          if (!proxy) {
            g_warning("%s", busError("power", foundation::GErrorPtr(error)).describe().c_str());
            settle();
            return;
          }
          properties =
              foundation::SignalConnection(proxy.get(), "g-properties-changed",
                                           G_CALLBACK((onSignal2<Impl, &Impl::update>)), this);
          update();
          settle();
        }));
  }

  void vanished() {
    queries.reset();
    properties = {};
    proxy.reset();
    if (state) {
      state.reset();
      changed.emit();
    }
    settle();
  }
};

Power::Power() : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  // UPower is started by D-Bus when it is first needed.
  impl->watch = std::make_unique<NameWatch>(
      G_BUS_TYPE_SYSTEM, kName, [impl](GDBusConnection* bus) { impl->appeared(bus); },
      [impl] { impl->vanished(); }, G_BUS_NAME_WATCHER_FLAGS_AUTO_START);
}

Power::~Power() = default;

const std::optional<PowerState>& Power::state() const { return impl_->state; }

Signal& Power::changed() { return impl_->changed; }
bool Power::settled() const { return impl_->settled; }

}  // namespace veyrune::services
