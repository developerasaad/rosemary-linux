// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/Activation.h"

#include <gio/gio.h>

#include <chrono>
#include <utility>

namespace veyrune::interface {

namespace {

constexpr const char* kSettings = "org.veyrune.Settings";
constexpr const char* kSettingsPath = "/org/veyrune/Settings";
// As the compositor waits for a launch's window.
constexpr std::chrono::seconds kLaunchWait{10};

std::string applicationId(const std::string& entryId) {
  return entryId.ends_with(".desktop") ? entryId.substr(0, entryId.size() - 8) : entryId;
}

}  // namespace

Activation::Activation(foundation::MainLoop& loop, CompositorLink& link,
                       services::Applications& applications, std::string settingsProgram,
                       std::function<void(const std::string&)> message)
    : loop_(loop),
      link_(link),
      applications_(applications),
      settingsProgram_(std::move(settingsProgram)),
      message_(std::move(message)) {}

const ApplicationWindow* Activation::window(const std::string& appId,
                                            const std::string& startupClass) const {
  if (const ApplicationWindow* found = link_.findApplication(appId)) {
    return found;
  }
  return startupClass.empty() ? nullptr : link_.findApplication(startupClass);
}

std::string Activation::startupClassOf(const std::string& entryId) const {
  if (const auto& entries = applications_.entries()) {
    for (const services::ApplicationEntry& entry : *entries) {
      if (entry.id == entryId) {
        return entry.startupClass;
      }
    }
  }
  return {};
}

void Activation::openFiles(const std::string& entryId, const std::vector<std::string>& uris) {
  const std::string appId = applicationId(entryId);
  const std::string startupClass = startupClassOf(entryId);
  if (window(appId, startupClass)) {
    // The running application raises itself with the token.
    link_.getToken({}, {}, [this, entryId, appId, uris](const std::string& token) {
      applications_.open(entryId, uris, report(appId), token);
    });
    return;
  }
  begin(appId, startupClass, [this, entryId, appId, uris](const std::string& token) {
    applications_.open(entryId, uris, report(appId), token);
  });
}

void Activation::open(const std::string& entryId) {
  const std::string appId = applicationId(entryId);
  const std::string startupClass = startupClassOf(entryId);
  if (const ApplicationWindow* open = window(appId, startupClass)) {
    link_.activate(open->id);
    return;
  }
  if (appId == kSettings) {
    openSettings({});
    return;
  }
  if (pending(appId)) {
    return;
  }
  begin(appId, startupClass, [this, entryId, appId](const std::string& token) {
    applications_.launch(entryId, report(appId), token);
  });
}

void Activation::openSettings(const std::string& screen) {
  if (const ApplicationWindow* open = window(kSettings, {})) {
    link_.activate(open->id);
    if (!screen.empty()) {
      sendToSettings(screen);
    }
    return;
  }
  if (pending(kSettings)) {
    // Its window is on the way; the screen follows once it runs.
    if (!screen.empty()) {
      sendToSettings(screen);
    }
    return;
  }
  begin(kSettings, {}, [this, screen](const std::string& token) {
    std::vector<std::string> command = {settingsProgram_};
    if (!screen.empty()) {
      command.push_back(screen);
    }
    applications_.run(kSettings, "Settings", command, token, report(kSettings));
  });
}

void Activation::begin(const std::string& appId, const std::string& startupClass,
                       std::function<void(const std::string&)> start) {
  Pending& waiting = pending_[appId];
  waiting.startupClass = startupClass;
  waiting.timeout = loop_.after(kLaunchWait, [this, appId] { pending_.erase(appId); });
  link_.getToken(appId, startupClass, std::move(start));
}

services::Completion Activation::report(const std::string& appId) {
  return [this, appId](const foundation::Result<void>& result) {
    if (!result) {
      pending_.erase(appId);
      link_.launchFailed(appId);
      message_(result.error().message);
    }
  };
}

void Activation::windowsChanged() {
  std::erase_if(pending_, [this](const auto& each) {
    return window(each.first, each.second.startupClass) != nullptr;
  });
}

void Activation::launchFailed(const std::string& appId) {
  if (pending_.erase(appId) > 0) {
    message_("Could not open " + appId + ": it showed no window");
  }
}

void Activation::sendToSettings(const std::string& screen) {
  services::connectBus(
      G_BUS_TYPE_SESSION, cancellable_.get(),
      [this, screen](foundation::Result<foundation::GObjectPtr<GDBusConnection>> bus) {
        if (!bus) {
          message_(bus.error().message);
          return;
        }
        // GApplication exports the action that Settings opens a screen with.
        GVariantBuilder parameters;
        g_variant_builder_init(&parameters, G_VARIANT_TYPE("av"));
        g_variant_builder_add(&parameters, "v", g_variant_new_string(screen.c_str()));
        GVariantBuilder platform;
        g_variant_builder_init(&platform, G_VARIANT_TYPE("a{sv}"));
        services::callMethod(bus.value().get(),
                             {kSettings, kSettingsPath, "org.gtk.Actions", "Activate",
                              g_variant_new("(sava{sv})", "open", &parameters, &platform),
                              G_DBUS_CALL_FLAGS_NO_AUTO_START},
                             cancellable_.get(),
                             [this](const foundation::Result<foundation::GVariantPtr>& reply) {
                               if (!reply) {
                                 message_(reply.error().message);
                               }
                             });
      });
}

}  // namespace veyrune::interface
