// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Configuration/SystemSettings.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"

namespace veyrune::services {
namespace {

constexpr const char* kTime = "org.freedesktop.timedate1";
constexpr const char* kTimePath = "/org/freedesktop/timedate1";
constexpr const char* kLocale = "org.freedesktop.locale1";
constexpr const char* kLocalePath = "/org/freedesktop/locale1";

using Answer = foundation::Result<foundation::GVariantPtr>;

}  // namespace

// Both services exit when idle, so properties are read again after each change
// rather than followed.
struct SystemSettings::Impl {
  std::optional<SystemSettingsState> state;
  SystemSettingsState next;
  int pending = 0;
  Signal changed;
  bool settled = false;
  void settle() {
    if (!std::exchange(settled, true)) {
      changed.emit();
    }
  }
  foundation::GObjectPtr<GDBusConnection> bus;
  Cancellable cancellable;

  void answered() {
    if (--pending > 0) {
      return;
    }
    if (state != next) {
      state = next;
      changed.emit();
    }
    settle();
  }

  void read() {
    if (!bus || pending > 0) {
      return;
    }
    pending = 2;
    callMethod(
        bus.get(),
        {kTime, kTimePath, "org.freedesktop.DBus.Properties", "GetAll",
         g_variant_new("(s)", kTime)},
        cancellable.get(), [this](const Answer& reply) {
          if (reply) {
            foundation::GVariantPtr values(g_variant_get_child_value(reply.value().get(), 0));
            const char* zone = nullptr;
            if (g_variant_lookup(values.get(), "Timezone", "&s", &zone)) {
              next.timezone = zone;
            }
            gboolean can = FALSE;
            gboolean on = FALSE;
            g_variant_lookup(values.get(), "CanNTP", "b", &can);
            g_variant_lookup(values.get(), "NTP", "b", &on);
            next.canSyncTime = can != FALSE;
            next.syncTime = on != FALSE;
          }
          answered();
        });
    callMethod(bus.get(),
               {kLocale, kLocalePath, "org.freedesktop.DBus.Properties", "Get",
                g_variant_new("(ss)", kLocale, "Locale")},
               cancellable.get(), [this](const Answer& reply) {
                 if (reply) {
                   GVariant* raw = nullptr;
                   g_variant_get(reply.value().get(), "(v)", &raw);
                   const foundation::GVariantPtr value(raw);
                   GVariantIter iterator;
                   g_variant_iter_init(&iterator, value.get());
                   const char* entry = nullptr;
                   next.locale.clear();
                   while (g_variant_iter_next(&iterator, "&s", &entry)) {
                     if (g_str_has_prefix(entry, "LANG=")) {
                       next.locale = entry + 5;
                     }
                   }
                 }
                 answered();
               });
  }

  void act(const char* name, const char* path, const char* method, GVariant* parameters,
           Completion done) {
    if (!bus) {
      g_variant_unref(g_variant_ref_sink(parameters));
      complete(cancellable.get(), std::move(done),
               foundation::Error{"system", "the system bus is not available"});
      return;
    }
    callMethod(
        bus.get(),
        {name, path, name, method, parameters, G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION},
        cancellable.get(), [this, done = std::move(done)](const Answer& reply) {
          read();
          if (done) {
            done(reply ? foundation::Result<void>() : foundation::Result<void>(reply.error()));
          }
        });
  }
};

SystemSettings::SystemSettings() : impl_(std::make_unique<Impl>()) {
  Impl* impl = impl_.get();
  connectBus(G_BUS_TYPE_SYSTEM, impl->cancellable.get(),
             [impl](foundation::Result<foundation::GObjectPtr<GDBusConnection>> bus) {
               if (bus) {
                 impl->bus = std::move(bus).value();
                 impl->read();
               } else {
                 impl->settle();
               }
             });
}

SystemSettings::~SystemSettings() = default;

const std::optional<SystemSettingsState>& SystemSettings::state() const { return impl_->state; }
Signal& SystemSettings::changed() { return impl_->changed; }
bool SystemSettings::settled() const { return impl_->settled; }

void SystemSettings::setTimezone(const std::string& zone, Completion done) {
  impl_->act(kTime, kTimePath, "SetTimezone", g_variant_new("(sb)", zone.c_str(), TRUE),
             std::move(done));
}

void SystemSettings::setSyncTime(bool on, Completion done) {
  impl_->act(kTime, kTimePath, "SetNTP", g_variant_new("(bb)", on ? TRUE : FALSE, TRUE),
             std::move(done));
}

void SystemSettings::setLocale(const std::string& locale, Completion done) {
  const std::string lang = "LANG=" + locale;
  const char* values[] = {lang.c_str(), nullptr};
  impl_->act(kLocale, kLocalePath, "SetLocale", g_variant_new("(^asb)", values, TRUE),
             std::move(done));
}

std::vector<std::string> timezones() {
  std::vector<std::string> zones = {"Etc/UTC"};
  std::ifstream input("/usr/share/zoneinfo/zone1970.tab");
  std::string each;
  while (std::getline(input, each)) {
    if (each.empty() || each.front() == '#') {
      continue;
    }
    std::istringstream columns(each);
    std::string countries;
    std::string coordinates;
    std::string zone;
    if (columns >> countries >> coordinates >> zone) {
      zones.push_back(zone);
    }
  }
  std::sort(zones.begin(), zones.end());
  return zones;
}

std::vector<std::string> locales() {
  std::vector<std::string> result;
  std::ifstream input("/usr/share/i18n/SUPPORTED");
  std::string each;
  while (std::getline(input, each)) {
    std::istringstream columns(each);
    std::string locale;
    std::string charset;
    if (columns >> locale >> charset && charset == "UTF-8") {
      result.push_back(locale);
    }
  }
  std::sort(result.begin(), result.end());
  return result;
}

}  // namespace veyrune::services
