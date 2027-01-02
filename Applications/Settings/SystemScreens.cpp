// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Security, date and time, language and region, and about.
#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Applications/Settings/Settings.h"
#include "Interface/Components/ListRow.h"
#include "Services/Authentication/Secret.h"
#include "Services/Configuration/Setup/Setup.h"
#include "Services/Configuration/SystemInfo.h"

namespace veyrune::interface {
namespace {

class SecurityScreen final : public SettingsScreen {
 public:
  explicit SecurityScreen(Settings& settings) : SettingsScreen(settings, "Security") {
    watch(context_.preferences.changed());
  }

  void populate() override {
    const int seconds = context_.preferences.state().lockSeconds;
    link("Screen timeout",
         seconds < 60 ? std::to_string(seconds) + " s" : std::to_string(seconds / 60) + " min",
         [this] { settings_.push(displayScreen()); });
    note("The screen locks when it turns off.");
    auto& password = link("Change password", {}, [this] { askPassword(); });
    icon(password, "passwords");
    note("Your sign-in and unlock password.");
  }

 private:
  void askPassword() {
    ask({.title = "Change password",
         .fields = {{"Current password", true}, {"New password", true}, {"Repeat new", true}},
         .accept = "Change",
         .accepted =
             [context = &context_](const std::vector<std::string>& values) {
               if (const std::string why = setup::checkPassword(values[1]); !why.empty()) {
                 context->message(why);
                 return;
               }
               if (values[1] != values[2]) {
                 context->message("The new passwords differ");
                 return;
               }
               auth::Secret current;
               auth::Secret next;
               if (!current.append(values[0]) || !next.append(values[1])) {
                 context->message("The password is too long");
                 return;
               }
               context->password.change(
                   std::move(current), std::move(next),
                   [context](const foundation::Result<void>& result) {
                     context->message(result ? std::string("Password changed")
                                             : "Not changed: " + result.error().message);
                   });
             },
         // What was typed is not thrown away by a stray tap.
         .dismissible = false});
  }
};

Settings::Factory timezoneScreen();

class DateTimeScreen final : public SettingsScreen {
 public:
  explicit DateTimeScreen(Settings& settings) : SettingsScreen(settings, "Date & time") {
    watch(context_.system.changed());
    watch(context_.preferences.changed());
  }

  bool loaded() const override { return context_.system.settled(); }
  void populate() override {
    const auto& system = context_.system.state();
    if (system && system->canSyncTime) {
      toggle("Set automatically", system->syncTime,
             [this](bool on) { context_.system.setSyncTime(on, context_.report("Network time")); });
    }
    link("Time zone", system ? system->timezone : "Unavailable",
         [this] { settings_.push(timezoneScreen()); });
    const services::PreferenceState preferences = context_.preferences.state();
    gap();
    toggle("24-hour clock", preferences.hour24, [this](bool on) {
      context_.preferences.update([on](services::PreferenceState& next) { next.hour24 = on; });
    });
  }
};

class TimezoneScreen final : public SettingsScreen {
 public:
  explicit TimezoneScreen(Settings& settings) : SettingsScreen(settings, "Time zone") {}

  bool loaded() const override { return context_.system.settled(); }
  void populate() override {
    const auto& system = context_.system.state();
    for (const std::string& zone : services::timezones()) {
      choice(zone, system && system->timezone == zone, [this, zone] {
        context_.system.setTimezone(zone, context_.report("Time zone"));
        settings_.pop();
      });
    }
  }
};

class LanguageScreen final : public SettingsScreen {
 public:
  explicit LanguageScreen(Settings& settings) : SettingsScreen(settings, "Language & region") {
    watch(context_.system.changed());
  }

  bool loaded() const override { return context_.system.settled(); }
  void populate() override {
    const auto& system = context_.system.state();
    const std::vector<std::string> available = services::locales();
    if (available.empty()) {
      state("No languages are available");
      return;
    }
    for (const std::string& locale : available) {
      choice(locale, system && system->locale == locale,
             [this, locale] { context_.system.setLocale(locale, context_.report("Language")); });
    }
    note(
        "Sets the language and formats of applications, from the next sign-in. "
        "Veyrune's own screens are in English.");
  }
};

class AdvancedScreen final : public SettingsScreen {
 public:
  explicit AdvancedScreen(Settings& settings) : SettingsScreen(settings, "Advanced") {
    watch(context_.preferences.changed());
  }
  void populate() override {
    caption("Files");
    toggle("Show hidden files", context_.preferences.state().showHidden, [this](bool on) {
      context_.preferences.update([on](services::PreferenceState& next) { next.showHidden = on; });
    });
    note(
        "Applies to Files, the home screen and choosing files. Copying and deleting a "
        "folder always include everything in it.");
  }
};

class AboutScreen final : public SettingsScreen {
 public:
  explicit AboutScreen(Settings& settings) : SettingsScreen(settings, "About device") {}

  void populate() override {
    std::vector<services::Fact> facts = services::aboutSystem();
    // Storage, with its icon, in a group of its own.
    const auto storage = std::find_if(facts.begin(), facts.end(),
                                      [](const auto& fact) { return fact.name == "Storage"; });
    for (auto fact = facts.begin(); fact != facts.end(); ++fact) {
      if (fact != storage) {
        row(fact->name, fact->value);
      }
    }
    if (storage != facts.end()) {
      gap();
      icon(row(storage->name, storage->value), "storage");
    }
  }
};

template <typename Screen>
Settings::Factory make() {
  return [](Settings& settings) { return std::make_unique<Screen>(settings); };
}

Settings::Factory timezoneScreen() { return make<TimezoneScreen>(); }

}  // namespace

Settings::Factory securityScreen() { return make<SecurityScreen>(); }
Settings::Factory dateTimeScreen() { return make<DateTimeScreen>(); }
Settings::Factory languageScreen() { return make<LanguageScreen>(); }
Settings::Factory advancedScreen() { return make<AdvancedScreen>(); }
Settings::Factory aboutScreen() { return make<AboutScreen>(); }

}  // namespace veyrune::interface
