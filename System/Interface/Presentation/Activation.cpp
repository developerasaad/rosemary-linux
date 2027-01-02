// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/Activation.h"

#include <gio/gio.h>

#include <chrono>
#include <utility>

#include "Foundation/Activation.h"

namespace veyrune::interface {
namespace {

constexpr const char* kSettings = "org.veyrune.Settings";
constexpr const char* kSettingsEntry = "org.veyrune.Settings.desktop";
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

const services::ApplicationEntry* Activation::entry(const std::string& entryId) const {
  if (const auto& entries = applications_.entries()) {
    for (const services::ApplicationEntry& each : *entries) {
      if (each.id == entryId) {
        return &each;
      }
    }
  }
  return nullptr;
}

std::string Activation::startupClassOf(const std::string& entryId) const {
  const services::ApplicationEntry* found = entry(entryId);
  return found ? found->startupClass : std::string();
}

void Activation::open(const std::string& entryId) {
  if (const services::ApplicationEntry* found = entry(entryId);
      found && !found->destination.empty() && !found->application.empty()) {
    present(found->application, found->destination, applicationId(entryId));
    return;
  }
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
    remind(appId, startupClass, {});
    return;
  }
  begin(appId, startupClass, {}, [this, entryId, appId](const std::string& token) {
    applications_.launch(entryId, report(appId), token);
  });
}

void Activation::openFiles(const std::string& entryId, const std::vector<std::string>& uris) {
  if (const services::ApplicationEntry* found = entry(entryId);
      found && found->presents && uris.size() == 1) {
    present(entryId, uris.front());
    return;
  }
  const std::string appId = applicationId(entryId);
  const std::string startupClass = startupClassOf(entryId);
  if (window(appId, startupClass)) {
    // The running application raises itself with the token.
    link_.getToken({}, {}, {}, [this, entryId, appId, uris](const std::string& token) {
      applications_.open(entryId, uris, report(appId), token);
    });
    return;
  }
  begin(appId, startupClass, {}, [this, entryId, appId, uris](const std::string& token) {
    applications_.open(entryId, uris, report(appId), token);
  });
}

void Activation::present(const std::string& entryId, const std::string& destination,
                         const std::string& launcher) {
  const std::string appId = applicationId(entryId);
  const std::string startupClass = startupClassOf(entryId);
  if (window(appId, startupClass)) {
    // The application shows it, and then comes up from the launcher.
    link_.getToken(appId, startupClass, launcher.empty() ? appId : launcher,
                   [this, appId, destination](const std::string& token) {
                     deliver(appId, destination, token);
                   });
    return;
  }
  if (pending(appId)) {
    pending_[appId].destination = destination;
    remind(appId, startupClass, launcher);
    return;
  }
  begin(appId, startupClass, launcher,
        [this, entryId, appId, destination](const std::string& token) {
          if (appId == kSettings) {
            std::vector<std::string> command = {settingsProgram_};
            if (!destination.empty()) {
              command.push_back(destination);
            }
            applications_.run(kSettings, "Settings", command, token, report(kSettings));
          } else {
            applications_.open(entryId, {destination}, report(appId), token);
          }
        });
}

void Activation::openSettings(const std::string& screen) {
  if (screen.empty()) {
    if (const ApplicationWindow* open = window(kSettings, {})) {
      link_.activate(open->id);  // as it was
      return;
    }
    if (pending(kSettings)) {
      remind(kSettings, {}, {});
      return;
    }
  }
  present(kSettingsEntry, screen);
}

void Activation::begin(const std::string& appId, const std::string& startupClass,
                       const std::string& launcher, std::function<void(const std::string&)> start) {
  Pending& waiting = pending_[appId];
  waiting.startupClass = startupClass;
  waiting.timeout = loop_.after(kLaunchWait, [this, appId] { pending_.erase(appId); });
  link_.getToken(appId, startupClass, launcher, std::move(start));
}

// The program is already starting; the compositor shows its launch again, should
// the user have left it meanwhile.
void Activation::remind(const std::string& appId, const std::string& startupClass,
                        const std::string& launcher) {
  link_.getToken(appId, startupClass, launcher, [](const std::string&) {});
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
  std::erase_if(pending_, [this](auto& each) {
    if (!window(each.first, each.second.startupClass)) {
      return false;
    }
    // What was asked for while it started.
    if (!each.second.destination.empty()) {
      link_.getToken({}, {}, {},
                     [this, appId = each.first, destination = each.second.destination](
                         const std::string& token) { deliver(appId, destination, token); });
    }
    return true;
  });
}

void Activation::launchFailed(const std::string& appId) {
  if (pending_.erase(appId) > 0) {
    message_("Could not open " + appId + ": it showed no window");
  }
}

void Activation::deliver(const std::string& appId, const std::string& destination,
                         const std::string& token) {
  services::connectBus(
      G_BUS_TYPE_SESSION, cancellable_.get(),
      [this, appId, destination,
       token](foundation::Result<foundation::GObjectPtr<GDBusConnection>> bus) {
        if (!bus) {
          message_(bus.error().message);
          return;
        }
        // GApplication exports the action through which it presents.
        GVariantBuilder parameters;
        g_variant_builder_init(&parameters, G_VARIANT_TYPE("av"));
        g_variant_builder_add(
            &parameters, "v",
            g_variant_new(foundation::kPresentType, destination.c_str(), token.c_str()));
        GVariantBuilder platform;
        g_variant_builder_init(&platform, G_VARIANT_TYPE("a{sv}"));
        const std::string path = foundation::applicationObjectPath(appId);
        services::callMethod(
            bus.value().get(),
            {appId.c_str(), path.c_str(), "org.gtk.Actions", "Activate",
             g_variant_new("(sava{sv})", foundation::kPresentAction, &parameters, &platform),
             G_DBUS_CALL_FLAGS_NO_AUTO_START},
            cancellable_.get(), [this](const foundation::Result<foundation::GVariantPtr>& reply) {
              if (!reply) {
                message_(reply.error().message);
              }
            });
      });
}

}  // namespace veyrune::interface
