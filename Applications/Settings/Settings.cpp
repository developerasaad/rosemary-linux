// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Settings/Settings.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"

namespace veyrune::interface {
namespace {

class RootScreen final : public SettingsScreen {
 public:
  explicit RootScreen(Settings& settings) : SettingsScreen(settings, "", true) {
    watch(context_.network.changed());
    watch(context_.bluetooth.changed());
    watch(context_.audio.changed());
    watch(context_.power.changed());
    watch(context_.preferences.changed());
  }

  void populate() override {
    std::string network = "Not connected";
    if (const auto& state = context_.network.state()) {
      for (const auto& each : state->networks) {
        if (each.active) {
          network = each.name;
        }
      }
    }
    link("Network & internet", network, [this] { settings_.push(wifiScreen()); });
    if (const auto& bluetooth = context_.bluetooth.state(); bluetooth && bluetooth->adapter) {
      link("Connected devices", bluetooth->powered ? "Bluetooth on" : "Bluetooth off",
           [this] { settings_.push(bluetoothScreen()); });
    }
    link("Display",
         std::string(context_.preferences.state().dark ? "Dark" : "Light") + " theme, wallpaper " +
             toolkit::kWallpaperNames.at(
                 static_cast<std::size_t>(context_.preferences.state().wallpaper)),
         [this] { settings_.push(displayScreen()); });
    if (context_.audio.state()) {
      link("Sound", "Volume and devices", [this] { settings_.push(soundScreen()); });
    }
    link("Notifications", "Waiting notifications and the lock screen",
         [this] { settings_.push(notificationsScreen()); });
    if (const auto& power = context_.power.state(); power && power->battery) {
      link("Battery", std::to_string(power->battery->percent) + "%",
           [this] { settings_.push(batteryScreen()); });
    }
    link("Security", "Screen lock and password", [this] { settings_.push(securityScreen()); });
    link("Date & time", "Time zone and clock", [this] { settings_.push(dateTimeScreen()); });
    link("Language & region", "System language", [this] { settings_.push(languageScreen()); });
    link("About device", "Model, software and storage", [this] { settings_.push(aboutScreen()); });
  }
};

}  // namespace

SettingsScreen::SettingsScreen(Settings& settings, const std::string& title, bool root)
    : toolkit::ListScreen(
          title, root ? std::function<void()>() : [&settings] { settings.pop(); },
          settings.topInset()),
      settings_(settings),
      context_(settings.context()) {}

void SettingsScreen::watch(services::Signal& signal) {
  subscriptions_.push_back(signal.connect([this] {
    if (!pending_) {
      pending_ = context_.loop.after(std::chrono::milliseconds(50), [this] {
        pending_.reset();
        update();
      });
    }
  }));
}

void SettingsScreen::repopulate() {
  rows().clearChildren();
  populate();
}

toolkit::ListRow& SettingsScreen::row(const std::string& title, const std::string& subtitle) {
  toolkit::ListRow& added = rows().emplace<toolkit::ListRow>(title);
  added.setSubtitle(subtitle);
  return added;
}

toolkit::ListRow& SettingsScreen::link(const std::string& title, const std::string& subtitle,
                                       std::function<void()> open) {
  toolkit::ListRow& added = row(title, subtitle);
  added.setTrailing(toolkit::Trailing::Chevron);
  added.setOnClick(std::move(open));
  return added;
}

toolkit::ListRow& SettingsScreen::toggle(const std::string& title, bool on,
                                         std::function<void(bool)> change,
                                         const std::string& subtitle) {
  toolkit::ListRow& added = row(title, subtitle);
  added.setTrailing(on ? toolkit::Trailing::SwitchOn : toolkit::Trailing::SwitchOff);
  added.setOnClick([on, change = std::move(change)] { change(!on); });
  return added;
}

void SettingsScreen::section(const std::string& title) {
  rows().emplace<toolkit::SectionHeader>(title);
}

void SettingsScreen::note(const std::string& text) {
  auto& panel =
      rows().emplace<toolkit::Panel>(std::nullopt, 0.0F, toolkit::Insets::symmetric(16, 8));
  auto& label = panel.emplace<toolkit::Label>(text, toolkit::TextRole::Label,
                                              toolkit::ColorRole::TextSecondary);
  label.setMaxLines(4);
}

void SettingsScreen::ask(toolkit::DialogRequest request) {
  request.owner = alive_;
  context_.dialogs.show(std::move(request));
}

void SettingsScreen::choose(const std::string& title, std::vector<std::string> options,
                            std::size_t selected, std::function<void(std::size_t)> chosen) {
  ask({.title = title,
       .choices = std::move(options),
       .selected = selected,
       .accepted = [chosen = std::move(chosen)](const auto& values) {
         chosen(static_cast<std::size_t>(std::stoul(values.front())));
       }});
}

Settings::Settings(Context& context, float topInset) : context_(context), topInset_(topInset) {
  stack_ = &emplace<toolkit::ScreenStack>();
}

void Settings::open(const std::string& name) {
  // A dialog of the screen being left does not stay over the next one.
  context_.dialogs.reject();
  history_ = {[](Settings& settings) { return std::make_unique<RootScreen>(settings); }};
  if (name == "wifi") {
    history_.push_back(wifiScreen());
  } else if (name == "bluetooth") {
    history_.push_back(bluetoothScreen());
  } else if (name == "display") {
    history_.push_back(displayScreen());
  } else if (name == "sound") {
    history_.push_back(soundScreen());
  } else if (name == "about") {
    history_.push_back(aboutScreen());
  }
  show(toolkit::Transition::None);
}

void Settings::push(Factory factory) {
  history_.push_back(std::move(factory));
  show(toolkit::Transition::Forward);
}

void Settings::pop() {
  if (history_.size() > 1) {
    history_.pop_back();
    show(toolkit::Transition::Back);
  }
}

void Settings::show(toolkit::Transition transition) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  // Copied, as populating may change the history.
  const Factory factory = history_.back();
  std::unique_ptr<SettingsScreen> screen = factory(*this);
  screen->populate();
  stack_->show(std::move(screen), transition);
}

bool Settings::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape) {
    pop();
    return true;
  }
  return false;
}

}  // namespace veyrune::interface
