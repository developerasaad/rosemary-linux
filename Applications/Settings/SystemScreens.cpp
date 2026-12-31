// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Security, date and time, language and region, and about.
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
  explicit SecurityScreen(Settings& settings) : SettingsScreen(settings, "Security") {}

  void populate() override {
    link("Screen timeout", "The screen locks when it turns off",
         [this] { settings_.push(displayScreen()); });
    auto& password = row("Change password", "Your sign-in and unlock password");
    password.setOnClick([this] { askPassword(); });
  }

 private:
  void askPassword() {
    context_.dialogs.show(
        {.title = "Change password",
         .fields = {{"Current password", true}, {"New password", true}, {"Repeat new", true}},
         .accept = "Change",
         .accepted = [context = &context_](const std::vector<std::string>& values) {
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
         }});
  }
};

Settings::Factory timezoneScreen();

class DateTimeScreen final : public SettingsScreen {
 public:
  explicit DateTimeScreen(Settings& settings) : SettingsScreen(settings, "Date & time") {
    watch(context_.system.changed());
    watch(context_.preferences.changed());
  }

  void populate() override {
    const auto& system = context_.system.state();
    if (system && system->canSyncTime) {
      toggle(
          "Set time automatically", system->syncTime,
          [this](bool on) { context_.system.setSyncTime(on, context_.report("Network time")); },
          "From network time servers");
    }
    link("Time zone", system ? system->timezone : "Unavailable",
         [this] { settings_.push(timezoneScreen()); });
    const services::PreferenceState state = context_.preferences.state();
    toggle("24-hour clock", state.hour24, [this, state](bool on) {
      auto next = state;
      next.hour24 = on;
      context_.preferences.set(next);
    });
  }
};

class TimezoneScreen final : public SettingsScreen {
 public:
  explicit TimezoneScreen(Settings& settings) : SettingsScreen(settings, "Time zone") {}

  void populate() override {
    const auto& system = context_.system.state();
    for (const std::string& zone : services::timezones()) {
      auto& choice = row(zone);
      choice.setTrailing(system && system->timezone == zone ? toolkit::Trailing::Check
                                                            : toolkit::Trailing::None);
      choice.setOnClick([this, zone] {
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

  void populate() override {
    const auto& system = context_.system.state();
    note(
        "Sets the language and formats of applications, from the next sign-in. "
        "Veyrune's own screens are in English.");
    const std::vector<std::string> available = services::locales();
    if (available.empty()) {
      note("No languages are available");
      return;
    }
    for (const std::string& locale : available) {
      auto& choice = row(locale);
      choice.setTrailing(system && system->locale == locale ? toolkit::Trailing::Check
                                                            : toolkit::Trailing::None);
      choice.setOnClick(
          [this, locale] { context_.system.setLocale(locale, context_.report("Language")); });
    }
  }
};

class AboutScreen final : public SettingsScreen {
 public:
  explicit AboutScreen(Settings& settings) : SettingsScreen(settings, "About device") {}

  void populate() override {
    for (const services::Fact& fact : services::aboutSystem()) {
      row(fact.name, fact.value);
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
Settings::Factory aboutScreen() { return make<AboutScreen>(); }

}  // namespace veyrune::interface
