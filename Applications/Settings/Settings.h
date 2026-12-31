// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Settings: a hierarchy of screens over the system services. Each screen shows
// the state of its service and asks it to change; none of it keeps its own copy.
#pragma once

#include <functional>
#include <memory>
#include <string>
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
  void repopulate();

  // Rows.
  toolkit::ListRow& row(const std::string& title, const std::string& subtitle = {});
  toolkit::ListRow& link(const std::string& title, const std::string& subtitle,
                         std::function<void()> open);
  toolkit::ListRow& toggle(const std::string& title, bool on, std::function<void(bool)> change,
                           const std::string& subtitle = {});
  void section(const std::string& title);
  void note(const std::string& text);
  // Shows a dialog whose callbacks act on this screen; they are dropped once the
  // screen has gone.
  void ask(toolkit::DialogRequest request);
  // A dialog that chooses one of the options.
  void choose(const std::string& title, std::vector<std::string> options, std::size_t selected,
              std::function<void(std::size_t)> chosen);

  Settings& settings_;
  Context& context_;

 private:
  std::vector<services::Subscription> subscriptions_;
  foundation::Source pending_;
  std::shared_ptr<const bool> alive_ = std::make_shared<const bool>(true);
};

class Settings final : public toolkit::View {
 public:
  using Factory = std::function<std::unique_ptr<SettingsScreen>(Settings&)>;

  // topInset keeps headers clear of the status bar.
  Settings(Context& context, float topInset);

  // Shows the root screen, or one by name below it: "wifi" or "bluetooth".
  void open(const std::string& name);
  void push(Factory factory);
  void pop();

  Context& context() { return context_; }
  float topInset() const { return topInset_; }

  bool handleKey(const toolkit::KeyEvent& event) override;

 private:
  void show(toolkit::Transition transition);

  Context& context_;
  float topInset_;
  toolkit::ScreenStack* stack_ = nullptr;
  std::vector<Factory> history_;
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
