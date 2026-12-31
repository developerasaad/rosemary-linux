// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Settings: a hierarchy of screens over the system services. Each screen shows
// the state of its service and asks it to change; none of it keeps its own copy.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Components/Context.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/ScreenHeader.h"
#include "Interface/Toolkit/ScreenStack.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

class Settings;

class SettingsScreen : public toolkit::ListScreen {
 public:
  SettingsScreen(Settings& settings, const std::string& title, bool root = false);

  // Fills the rows.
  virtual void populate() = 0;
  // A watched service changed. By default the rows are made again.
  virtual void update() { repopulate(); }

 protected:
  // Calls update() after each change of the signal, from the loop.
  void watch(services::Signal& signal);
  // Makes the rows again from populate(). Rows that stay keep their view, so
  // that only what changed is drawn.
  void repopulate();

  // Rows.
  toolkit::ListRow& row(const std::string& title, const std::string& subtitle = {});
  toolkit::ListRow& link(const std::string& title, const std::string& subtitle,
                         std::function<void()> open);
  toolkit::ListRow& toggle(const std::string& title, bool on, std::function<void(bool)> change,
                           const std::string& subtitle = {});
  void section(const std::string& title);
  void note(const std::string& text);
  // A view of its own among the rows, made anew each time.
  template <typename T, typename... Arguments>
  T& custom(Arguments&&... arguments) {
    drop();
    T& added = rows().emplace<T>(std::forward<Arguments>(arguments)...);
    made(Kind::View, {});
    return added;
  }
  // Shows a dialog whose callbacks act on this screen; they are dropped once the
  // screen has gone.
  void ask(toolkit::DialogRequest request);
  // A dialog that chooses one of the options.
  void choose(const std::string& title, std::vector<std::string> options, std::size_t selected,
              std::function<void(std::size_t)> chosen);

  Settings& settings_;
  Context& context_;

 private:
  friend class Settings;
  enum class Kind { Row, Section, Note, View };
  // The child at the cursor if it was made as this, which is then kept.
  toolkit::View* reuse(Kind kind, const std::string& key);
  // Removes the children from the cursor on.
  void drop();
  // Records the child just added at the cursor.
  void made(Kind kind, const std::string& key);
  // What made each of the rows' children, in order.
  std::vector<std::pair<Kind, std::string>> made_;
  std::size_t cursor_ = 0;
  std::vector<services::Subscription> subscriptions_;
  foundation::Source pending_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
};

class Settings final : public toolkit::View {
 public:
  using Factory = std::function<std::unique_ptr<SettingsScreen>(Settings&)>;

  // topInset keeps headers clear of the status bar.
  Settings(Context& context, float topInset);

  // Shows a screen by name, such as "wifi", above what is shown; an empty name
  // keeps what is shown, the root screen at first.
  void open(const std::string& name);
  // name is that of an area which open() knows, so that it is not stacked twice.
  void push(Factory factory, std::string name = {});
  void pop();

  Context& context() { return context_; }
  float topInset() const { return topInset_; }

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
  void back(std::size_t depth);
  void keep(std::unique_ptr<toolkit::View> left);

  Context& context_;
  float topInset_;
  toolkit::ScreenStack* stack_ = nullptr;
  std::vector<Entry> history_;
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
Settings::Factory aboutScreen();

}  // namespace veyrune::interface
