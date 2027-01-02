// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Settings/Settings.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/SymbolButton.h"

namespace veyrune::interface {
namespace {

// Settings' own navigation: a deeper screen slides over the one it came from,
// which trails and dims.
constexpr toolkit::ScreenMotion kNavigation{
    .curve = foundation::Curve::spring(0.36F, 1.0F), .parallax = 0.3F, .shade = 0.12F};

constexpr float kBarHeight = 48;
constexpr float kRowHeight = 48;
constexpr float kIconSize = 36;

// The bar of a screen below the root: Back at the start and the title in the
// middle.
class Bar final : public toolkit::View {
 public:
  Bar(Images& images, const std::string& title, std::function<void()> back) {
    title_ = &emplace<toolkit::Label>(title, toolkit::TextRole::Headline);
    title_->setAlignment(toolkit::TextAlignment::Center);
    back_ = &emplace<toolkit::SymbolButton>(images, "action/back", "Back");
    back_->setOnClick(std::move(back));
  }

 protected:
  SkSize onMeasure(const toolkit::Constraints& constraints, const toolkit::Appearance&) override {
    return {constraints.maxWidth, kBarHeight};
  }
  void layoutChildren(const toolkit::Appearance& appearance) override {
    // The same room on both sides keeps the title in the middle of the screen.
    constexpr float kSide = 52;
    title_->arrange(
        SkRect::MakeXYWH(kSide, 0, std::max(size().width() - 2 * kSide, 0.0F), size().height()),
        appearance);
    back_->arrange(SkRect::MakeXYWH(4, 0, kSide - 4, size().height()), appearance);
  }

 private:
  toolkit::Label* title_ = nullptr;
  toolkit::SymbolButton* back_ = nullptr;
};

class RootScreen final : public SettingsScreen {
 public:
  explicit RootScreen(Settings& settings) : SettingsScreen(settings, "Settings", true) {
    watch(context_.network.changed());
    watch(context_.bluetooth.changed());
    watch(context_.audio.changed());
    watch(context_.power.changed());
    watch(context_.preferences.changed());
    watch(context_.theme.changed());
  }

  bool loaded() const override {
    return context_.network.settled() && context_.bluetooth.settled() && context_.audio.settled() &&
           context_.power.settled();
  }
  void populate() override {
    const auto& network = context_.network.state();
    std::string wifi = "Not connected";
    if (network && !network->wifiEnabled) {
      wifi = "Off";
    } else if (network) {
      for (const auto& each : network->networks) {
        if (each.active) {
          wifi = each.name;
        }
      }
    }
    area("Wi-Fi", "wifi", wifi, wifiScreen(), "wifi");
    if (const auto& bluetooth = context_.bluetooth.state(); bluetooth && bluetooth->adapter) {
      area("Bluetooth", "bluetooth", bluetooth->powered ? "On" : "Off", bluetoothScreen(),
           "bluetooth");
    }
    gap();
    area("Notifications", "notifications", {}, notificationsScreen(), "notifications");
    if (context_.audio.state()) {
      area("Sound", "sound", {}, soundScreen(), "sound");
    }
    gap();
    area("Display", "display", {}, displayScreen(), "display");
    if (const auto& power = context_.power.state(); power && power->battery) {
      area("Battery", "battery", std::to_string(power->battery->percent) + "%", batteryScreen(),
           "battery");
    }
    area("Security", "security", {}, securityScreen(), "security");
    gap();
    area("Date & time", "datetime", {}, dateTimeScreen(), "datetime");
    area("Language & region", "language", {}, languageScreen(), "language");
    area("Advanced", "general", {}, advancedScreen(), "advanced");
    area("About device", "about", {}, aboutScreen(), "about");
  }

 private:
  void area(const std::string& title, const std::string& iconName, const std::string& value,
            Settings::Factory factory, const std::string& name) {
    toolkit::ListRow& added = link(title, value, [this, factory = std::move(factory), name] {
      settings_.push(factory, name);
    });
    icon(added, iconName);
  }
};

}  // namespace

SettingsScreen::SettingsScreen(Settings& settings, const std::string& title, bool root)
    : toolkit::ScreenPanel(), settings_(settings), context_(settings.context()) {
  auto& column = emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  if (!root) {
    column.emplace<Bar>(context_.images, title, [&settings] { settings.pop(); });
  }
  top_ = &column.emplace<toolkit::Linear>(toolkit::Axis::Vertical);
  auto& scroll = column.emplace<toolkit::ScrollView>();
  scroll.setFlex(1);
  list_ = &scroll.setContent(
      std::make_unique<toolkit::GroupedList>(true, toolkit::Insets{16, 4, 16, 32}));
  if (root) {
    list_->emplace<toolkit::GroupBreak>(toolkit::GroupBreak::Kind::Title, title);
    made(Kind::Break, "title");
  }
}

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
  // The large title of the root screen stays first.
  cursor_ = !made_.empty() && made_.front() == std::pair(Kind::Break, std::string("title")) ? 1 : 0;
  populate();
  drop();
}

toolkit::View* SettingsScreen::reuse(Kind kind, const std::string& key) {
  if (cursor_ >= made_.size() || made_[cursor_] != std::pair(kind, key)) {
    drop();
    return nullptr;
  }
  return list_->children()[cursor_++].get();
}

void SettingsScreen::drop() {
  while (made_.size() > cursor_) {
    toolkit::View& last = *list_->children().back();
    icons_.erase(&last);
    list_->remove(last);
    made_.pop_back();
  }
}

void SettingsScreen::made(Kind kind, const std::string& key) {
  made_.emplace_back(kind, key);
  ++cursor_;
}

toolkit::ListRow& SettingsScreen::row(const std::string& title, const std::string& value) {
  auto* kept = static_cast<toolkit::ListRow*>(reuse(Kind::Row, title));
  if (!kept) {
    kept = &list_->emplace<toolkit::ListRow>(title);
    kept->setPreferredSize({0, kRowHeight});
    made(Kind::Row, title);
  }
  kept->setValue(value);
  kept->setSubtitle({});
  // A switch stays until it is set again, so that it travels rather than jumps.
  if (kept->trailing() != toolkit::Trailing::SwitchOn &&
      kept->trailing() != toolkit::Trailing::SwitchOff) {
    kept->setTrailing(toolkit::Trailing::None);
  }
  kept->setOnClick({});
  return *kept;
}

toolkit::ListRow& SettingsScreen::link(const std::string& title, const std::string& value,
                                       std::function<void()> open) {
  toolkit::ListRow& added = row(title, value);
  added.setTrailing(toolkit::Trailing::Chevron);
  added.setOnClick(std::move(open));
  return added;
}

toolkit::ListRow& SettingsScreen::toggle(const std::string& title, bool on,
                                         std::function<void(bool)> change) {
  toolkit::ListRow& added = row(title);
  added.setTrailing(on ? toolkit::Trailing::SwitchOn : toolkit::Trailing::SwitchOff);
  added.setOnClick([on, change = std::move(change)] { change(!on); });
  return added;
}

toolkit::ListRow& SettingsScreen::choice(const std::string& title, bool chosen,
                                         std::function<void()> choose) {
  toolkit::ListRow& added = row(title);
  added.setTrailing(chosen ? toolkit::Trailing::Check : toolkit::Trailing::None);
  added.setOnClick(std::move(choose));
  return added;
}

toolkit::ListRow& SettingsScreen::action(const std::string& title, std::function<void()> act) {
  toolkit::ListRow& added = row(title);
  added.setAction(true);
  added.setOnClick(std::move(act));
  return added;
}

void SettingsScreen::icon(toolkit::ListRow& row, const std::string& name) {
  // A new row keeps the icon's room while the icon loads.
  if (!icons_.contains(&row)) {
    row.setTile(nullptr);
  }
  RowIcon& icon = icons_[&row];
  icon.row = &row;
  icon.name = name;
  load(icon);
}

void SettingsScreen::load(RowIcon& icon) {
  context_.images.packaged(
      icon.slot, "settings/" + icon.name, kIconSize, appearance().dark,
      [row = icon.row](sk_sp<SkImage> image) { row->setTile(std::move(image)); });
}

void SettingsScreen::appearanceChanged() {
  for (auto& [view, icon] : icons_) {
    load(icon);
  }
}

void SettingsScreen::separate(toolkit::GroupBreak::Kind kind, const std::string& text) {
  const std::string key = std::to_string(static_cast<int>(kind)) + ' ' + text;
  if (!reuse(Kind::Break, key)) {
    list_->emplace<toolkit::GroupBreak>(kind, text);
    made(Kind::Break, key);
  }
}

void SettingsScreen::gap() { separate(toolkit::GroupBreak::Kind::Gap, {}); }

void SettingsScreen::caption(const std::string& title) {
  separate(toolkit::GroupBreak::Kind::Caption, title);
}

void SettingsScreen::note(const std::string& text) {
  separate(toolkit::GroupBreak::Kind::Note, text);
}

void SettingsScreen::state(const std::string& text) {
  if (reuse(Kind::Break, "state " + text)) {
    return;
  }
  auto& frame = list_->emplace<toolkit::GroupBreak>(toolkit::GroupBreak::Kind::Plain);
  auto& label = frame.emplace<toolkit::Label>(text, toolkit::TextRole::Label,
                                              toolkit::ColorRole::TextSecondary);
  label.setAlignment(toolkit::TextAlignment::Center);
  label.setMaxLines(3);
  label.setPreferredSize({0, 96});
  made(Kind::Break, "state " + text);
}

void SettingsScreen::ask(toolkit::DialogRequest request) {
  request.owner = alive_;
  context_.dialogs.show(std::move(request));
}

std::optional<SkRect> SettingsScreen::rowRect(const std::string& title) const {
  for (std::size_t i = 0; i < made_.size() && i < list_->children().size(); ++i) {
    if (made_[i] == std::pair(Kind::Row, title)) {
      return list_->children()[i]->boundsInSurface();
    }
  }
  return std::nullopt;
}

void SettingsScreen::dropdown(const std::string& row, const std::vector<std::string>& options,
                              std::size_t selected,
                              const std::function<void(std::size_t)>& chosen) {
  std::vector<toolkit::MenuItem> items;
  for (std::size_t i = 0; i < options.size(); ++i) {
    items.push_back({.kind = toolkit::MenuItem::Kind::Radio,
                     .label = options[i],
                     .activate = [chosen, i] { chosen(i); },
                     .checked = i == selected});
  }
  context_.menus.show({.items = std::move(items),
                       .placement = toolkit::MenuPlacement::Dropdown,
                       .anchor = [this, row] { return rowRect(row); },
                       .owner = std::weak_ptr<const void>(alive_),
                       .key = row});
}

Settings::Settings(Context& context) : context_(context) {
  stack_ = &emplace<toolkit::ScreenStack>(kNavigation);
  stack_->setOnLeft([this](std::unique_ptr<toolkit::View> left) { keep(std::move(left)); });
  for (services::Signal* signal :
       {&context_.network.changed(), &context_.bluetooth.changed(), &context_.audio.changed(),
        &context_.power.changed(), &context_.backlight.changed(), &context_.system.changed()}) {
    subscriptions_.push_back(signal->connect([this] { settle(); }));
  }
}

void Settings::whenReady(std::function<void()> done) {
  ready_ = std::move(done);
  settle();
}

void Settings::settle() {
  if (!ready_ || history_.empty() || !history_.back().screen->loaded()) {
    return;
  }
  // Now, rather than after the screen's own delay for changes.
  history_.back().screen->update();
  const auto done = std::exchange(ready_, nullptr);
  done();
}

void Settings::open(const std::string& name) {
  if (history_.empty()) {
    descend(
        {}, [](Settings& settings) { return std::make_unique<RootScreen>(settings); },
        toolkit::Transition::None);
  }
  static const std::array<std::pair<const char*, Factory (*)()>, 11> kAreas = {
      {{"wifi", wifiScreen},
       {"bluetooth", bluetoothScreen},
       {"display", displayScreen},
       {"sound", soundScreen},
       {"notifications", notificationsScreen},
       {"battery", batteryScreen},
       {"security", securityScreen},
       {"datetime", dateTimeScreen},
       {"language", languageScreen},
       {"advanced", advancedScreen},
       {"about", aboutScreen}}};
  const auto area = std::find_if(kAreas.begin(), kAreas.end(),
                                 [&name](const auto& each) { return name == each.first; });
  if (area == kAreas.end() || history_.back().name == name) {
    return;
  }
  // Nothing of the screen being left stays over the one asked for.
  context_.menus.close(false);
  context_.dialogs.reject(false);
  // An area that is open below is shown again, with what was done there.
  for (std::size_t i = 0; i < history_.size(); ++i) {
    if (history_[i].name == name) {
      back(i + 1, toolkit::Transition::None);
      return;
    }
  }
  back(1, toolkit::Transition::None);
  descend(name, area->second(), toolkit::Transition::None);
}

void Settings::push(Factory factory, std::string name) {
  descend(std::move(name), factory, toolkit::Transition::Forward);
}

void Settings::pop() {
  if (history_.size() > 1) {
    back(history_.size() - 1);
  }
}

void Settings::refresh() {
  if (!history_.empty()) {
    history_.back().screen->update();
  }
}

void Settings::descend(std::string name, const Factory& factory, toolkit::Transition transition) {
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  // A screen still leaving goes first, so that its end does not undo what the
  // next one starts, such as a search for devices.
  stack_->settle();
  std::unique_ptr<SettingsScreen> screen = factory(*this);
  SettingsScreen& shown = *screen;
  history_.push_back({.name = std::move(name), .screen = &shown, .held = nullptr});
  stack_->show(std::move(screen), transition);
  // Once shown, so that it is filled with the appearance it is shown with.
  shown.repopulate();
}

void Settings::back(std::size_t depth, toolkit::Transition transition) {
  if (depth == 0 || depth >= history_.size()) {
    return;
  }
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  // A screen still leaving is handed back first.
  stack_->settle();
  history_.resize(depth);
  std::unique_ptr<toolkit::View> below = std::move(history_.back().held);
  if (below) {
    stack_->show(std::move(below), transition);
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
