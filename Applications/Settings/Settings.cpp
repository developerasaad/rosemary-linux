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

// Settings' own navigation: a deeper screen slides over the one it came from,
// which trails and dims.
constexpr toolkit::ScreenMotion kNavigation{
    .curve = foundation::Curve::spring(0.36F, 1.0F), .parallax = 0.3F, .shade = 0.12F};

class RootScreen final : public SettingsScreen {
 public:
  explicit RootScreen(Settings& settings) : SettingsScreen(settings, "Settings", true) {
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
    link("Network & internet", network, [this] { settings_.push(wifiScreen(), "wifi"); });
    if (const auto& bluetooth = context_.bluetooth.state(); bluetooth && bluetooth->adapter) {
      link("Connected devices", bluetooth->powered ? "Bluetooth on" : "Bluetooth off",
           [this] { settings_.push(bluetoothScreen(), "bluetooth"); });
    }
    link("Display",
         std::string(context_.preferences.state().dark ? "Dark" : "Light") + " theme, wallpaper " +
             toolkit::kWallpaperNames.at(
                 static_cast<std::size_t>(context_.preferences.state().wallpaper)),
         [this] { settings_.push(displayScreen(), "display"); });
    if (context_.audio.state()) {
      link("Sound", "Volume and devices", [this] { settings_.push(soundScreen(), "sound"); });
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
    link("About device", "Model, software and storage",
         [this] { settings_.push(aboutScreen(), "about"); });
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
  cursor_ = 0;
  populate();
  drop();
}

toolkit::View* SettingsScreen::reuse(Kind kind, const std::string& key) {
  if (cursor_ >= made_.size() || made_[cursor_] != std::pair(kind, key)) {
    drop();
    return nullptr;
  }
  return rows().children()[cursor_++].get();
}

void SettingsScreen::drop() {
  while (made_.size() > cursor_) {
    rows().remove(*rows().children().back());
    made_.pop_back();
  }
}

void SettingsScreen::made(Kind kind, const std::string& key) {
  made_.emplace_back(kind, key);
  ++cursor_;
}

toolkit::ListRow& SettingsScreen::row(const std::string& title, const std::string& subtitle) {
  auto* kept = static_cast<toolkit::ListRow*>(reuse(Kind::Row, title));
  if (!kept) {
    kept = &rows().emplace<toolkit::ListRow>(title);
    made(Kind::Row, title);
  }
  kept->setSubtitle(subtitle);
  kept->setTrailing(toolkit::Trailing::None);
  kept->setOnClick({});
  return *kept;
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
  if (!reuse(Kind::Section, title)) {
    rows().emplace<toolkit::SectionHeader>(title);
    made(Kind::Section, title);
  }
}

void SettingsScreen::note(const std::string& text) {
  if (reuse(Kind::Note, text)) {
    return;
  }
  auto& panel =
      rows().emplace<toolkit::Panel>(std::nullopt, 0.0F, toolkit::Insets::symmetric(16, 8));
  auto& label = panel.emplace<toolkit::Label>(text, toolkit::TextRole::Label,
                                              toolkit::ColorRole::TextSecondary);
  label.setMaxLines(4);
  made(Kind::Note, text);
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
  stack_ = &emplace<toolkit::ScreenStack>(kNavigation);
  stack_->setOnLeft([this](std::unique_ptr<toolkit::View> left) { keep(std::move(left)); });
}

void Settings::open(const std::string& name) {
  if (history_.empty()) {
    descend(
        {}, [](Settings& settings) { return std::make_unique<RootScreen>(settings); },
        toolkit::Transition::None);
  }
  Factory factory;
  if (name == "wifi") {
    factory = wifiScreen();
  } else if (name == "bluetooth") {
    factory = bluetoothScreen();
  } else if (name == "display") {
    factory = displayScreen();
  } else if (name == "sound") {
    factory = soundScreen();
  } else if (name == "about") {
    factory = aboutScreen();
  }
  if (!factory || history_.back().name == name) {
    return;
  }
  // A dialog of the screen being left does not stay over the next one.
  context_.dialogs.reject();
  // An area that is open below goes back to it, with what was done there.
  for (std::size_t i = 0; i < history_.size(); ++i) {
    if (history_[i].name == name) {
      back(i + 1);
      return;
    }
  }
  descend(name, factory, toolkit::Transition::None);
}

void Settings::push(Factory factory, std::string name) {
  descend(std::move(name), factory, toolkit::Transition::Forward);
}

void Settings::pop() {
  if (history_.size() > 1) {
    back(history_.size() - 1);
  }
}

void Settings::descend(std::string name, const Factory& factory, toolkit::Transition transition) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  std::unique_ptr<SettingsScreen> screen = factory(*this);
  screen->repopulate();
  history_.push_back({.name = std::move(name), .screen = screen.get(), .held = nullptr});
  stack_->show(std::move(screen), transition);
}

void Settings::back(std::size_t depth) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  // A screen still leaving is handed back first.
  stack_->settle();
  history_.resize(depth);
  std::unique_ptr<toolkit::View> below = std::move(history_.back().held);
  if (below) {
    stack_->show(std::move(below), toolkit::Transition::Back);
    // Its service may have changed while it was out of sight. Updated once it is
    // shown, with the appearance it is shown with.
    history_.back().screen->update();
  }
}

void Settings::keep(std::unique_ptr<toolkit::View> left) {
  for (Entry& entry : history_) {
    if (entry.screen == left.get()) {
      entry.held = std::move(left);
      return;
    }
  }
}

bool Settings::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && (event.keysym == XKB_KEY_Escape || event.keysym == XKB_KEY_XF86Back) &&
      history_.size() > 1) {
    pop();
    return true;
  }
  return false;
}

}  // namespace veyrune::interface
