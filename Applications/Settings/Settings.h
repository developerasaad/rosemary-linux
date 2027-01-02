// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Settings: a hierarchy of screens over the system services. Each screen shows
// the state of its service and asks it to change; none of it keeps its own copy.
// The screens, their grouped lists and the navigation between them are the
// application's own.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Components/Context.h"
#include "Interface/Components/GroupedList.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

class Settings;

class SettingsScreen : public toolkit::ScreenPanel {
 public:
  // The root screen has a large title in its list; the others a bar with Back.
  SettingsScreen(Settings& settings, const std::string& title, bool root = false);

  // Fills the list.
  virtual void populate() = 0;
  // A watched service, or how things are drawn, changed. By default the list is
  // made again.
  virtual void update() { repopulate(); }
  // Whether what it shows has been heard from its services, so that it can be
  // shown without rows appearing under the user's eyes.
  virtual bool loaded() const { return true; }
  // Rows' icons have a dark form.
  void appearanceChanged() override;

 protected:
  // Calls update() after each change of the signal, from the loop.
  void watch(services::Signal& signal);
  // Makes the list again from populate(). Rows that stay keep their view, so
  // that only what changed is drawn.
  void repopulate();
  // Where the row of this title is, in surface coordinates.
  std::optional<SkRect> rowRect(const std::string& title) const;

  // Rows of the current group, identified by their title.
  toolkit::ListRow& row(const std::string& title, const std::string& value = {});
  toolkit::ListRow& link(const std::string& title, const std::string& value,
                         std::function<void()> open);
  toolkit::ListRow& toggle(const std::string& title, bool on, std::function<void(bool)> change);
  toolkit::ListRow& choice(const std::string& title, bool chosen, std::function<void()> choose);
  toolkit::ListRow& action(const std::string& title, std::function<void()> act);
  // Gives a row the Vetrio Settings icon of this name, such as "wifi".
  void icon(toolkit::ListRow& row, const std::string& name);

  // Ends the group, before the next one.
  void gap();
  // Ends the group and names the next one.
  void caption(const std::string& title);
  // Explains the group above.
  void note(const std::string& text);
  // Says why there is nothing to show.
  void state(const std::string& text);

  // A view of its own in the current group, made anew each time.
  template <typename T, typename... Arguments>
  T& custom(Arguments&&... arguments) {
    drop();
    T& added = list().template emplace<T>(std::forward<Arguments>(arguments)...);
    made(Kind::View, {});
    return added;
  }
  // As custom(), inset from the edges of the group, as a field or a slider.
  template <typename T, typename... Arguments>
  T& inset(Arguments&&... arguments) {
    auto& frame = custom<toolkit::Panel>(std::nullopt, 0.0F, toolkit::Insets::symmetric(12, 6));
    return frame.template emplace<T>(std::forward<Arguments>(arguments)...);
  }
  // As custom(), on no group.
  template <typename T, typename... Arguments>
  T& plain(Arguments&&... arguments) {
    drop();
    auto& frame = list().template emplace<toolkit::GroupBreak>(toolkit::GroupBreak::Kind::Plain);
    made(Kind::View, {});
    return frame.template emplace<T>(std::forward<Arguments>(arguments)...);
  }
  // A view between the bar and the list, which does not scroll.
  toolkit::Linear& top() { return *top_; }

  // Shows a dialog whose callbacks act on this screen; they are dropped once the
  // screen has gone.
  void ask(toolkit::DialogRequest request);
  // A dropdown of the options below the row of this title, the selected one
  // ticked.
  void dropdown(const std::string& row, const std::vector<std::string>& options,
                std::size_t selected, const std::function<void(std::size_t)>& chosen);

  Settings& settings_;
  Context& context_;

 private:
  friend class Settings;

  enum class Kind { Row, Break, View };

  toolkit::GroupedList& list() { return *list_; }
  // The child at the cursor if it was made as this, which is then kept.
  toolkit::View* reuse(Kind kind, const std::string& key);
  // Removes the children from the cursor on.
  void drop();
  // Records the child just added at the cursor.
  void made(Kind kind, const std::string& key);
  void separate(toolkit::GroupBreak::Kind kind, const std::string& text);

  toolkit::Linear* top_ = nullptr;
  toolkit::GroupedList* list_ = nullptr;
  // What made each of the list's children, in order.
  std::vector<std::pair<Kind, std::string>> made_;
  std::size_t cursor_ = 0;
  // The icon of each row that has one.
  struct RowIcon {
    toolkit::ListRow* row = nullptr;
    std::string name;
    ImageSlot slot;
  };
  // Asks for a row's icon in the appearance shown.
  void load(RowIcon& icon);
  std::map<const toolkit::View*, RowIcon> icons_;
  std::vector<services::Subscription> subscriptions_;
  foundation::Source pending_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
};

class Settings final : public toolkit::View {
 public:
  using Factory = std::function<std::unique_ptr<SettingsScreen>(Settings&)>;

  explicit Settings(Context& context);

  // Shows what a start or a later request asked for, by name, such as "wifi",
  // at once, with Back leading to the root screen; an empty or unknown name keeps
  // what is shown, the root screen at first.
  void open(const std::string& name);
  // name is that of an area which open() knows, so that it is not stacked twice.
  void push(Factory factory, std::string name = {});
  void pop();
  // Calls done once the screen shown has what it shows, drawn with it; at once
  // if it already has. A later call replaces one that still waits.
  void whenReady(std::function<void()> done);
  // Draws the screen shown anew, as after a change of the scale of the display.
  void refresh();
  Context& context() { return context_; }
  bool handleKey(const toolkit::KeyEvent& event) override;

 private:
  // A screen on the way to the one shown. The shown one is in the stack; those
  // below are held here with their scroll position and input.
  struct Entry {
    std::string name;
    SettingsScreen* screen = nullptr;
    std::unique_ptr<toolkit::View> held;
  };

  void descend(std::string name, const Factory& factory, toolkit::Transition transition);
  // Shows the screen below the current one again.
  void back(std::size_t depth, toolkit::Transition transition = toolkit::Transition::Back);
  void keep(std::unique_ptr<toolkit::View> left);

  void settle();
  Context& context_;
  toolkit::ScreenStack* stack_ = nullptr;
  std::vector<Entry> history_;
  std::function<void()> ready_;  // waiting for the screen shown
  std::vector<services::Subscription> subscriptions_;
};

// The factories of the screens of each area.
Settings::Factory wifiScreen();
Settings::Factory bluetoothScreen();
Settings::Factory displayScreen();
Settings::Factory soundScreen();
Settings::Factory notificationsScreen();
Settings::Factory batteryScreen();
Settings::Factory securityScreen();
Settings::Factory dateTimeScreen();
Settings::Factory languageScreen();
Settings::Factory advancedScreen();
Settings::Factory aboutScreen();

}  // namespace veyrune::interface
