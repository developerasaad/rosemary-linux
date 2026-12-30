// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Navigation.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace veyrune::shell {
namespace {

using graphics::Toplevel;

Toplevel window(std::uint64_t id, bool activated = false, std::uint64_t parent = 0) {
  return {.id = id,
          .appId = "org.example.App" + std::to_string(id),
          .activated = activated,
          .parent = parent};
}

std::vector<std::uint64_t> ids(const std::vector<Toplevel>& toplevels) {
  std::vector<std::uint64_t> result;
  for (const Toplevel& toplevel : toplevels) {
    result.push_back(toplevel.id);
  }
  return result;
}

TEST(Navigation, HidesHomeWhenAWindowIsActivatedAndReturnsWhenTheLastOneCloses) {
  Navigation navigation;
  EXPECT_EQ(navigation.screen(), Screen::Home);
  navigation.update({window(1)});
  EXPECT_EQ(navigation.screen(), Screen::Home) << "not activated yet";
  navigation.update({window(1, true)});
  EXPECT_EQ(navigation.screen(), Screen::Application);
  navigation.update({window(1), window(2, true)});
  navigation.update({window(1, true)});
  EXPECT_EQ(navigation.screen(), Screen::Application);
  navigation.update({});
  EXPECT_EQ(navigation.screen(), Screen::Home);
}

TEST(Navigation, StaysHomeWhenTheWindowBehindItCloses) {
  Navigation navigation;
  navigation.update({window(1, true), window(2)});
  navigation.goHome();
  // The compositor closes the first window, then activates the other one.
  navigation.update({window(2)});
  navigation.update({window(2, true)});
  EXPECT_EQ(navigation.screen(), Screen::Home);
  navigation.update({window(2), window(3, true)});
  EXPECT_EQ(navigation.screen(), Screen::Application) << "a new window is shown";
}

TEST(Navigation, StaysHomeWhenAWindowGetsTheFocusBack) {
  Navigation navigation;
  navigation.update({window(1, true)});
  navigation.goHome();
  // A prompt takes the keyboard and gives it back.
  navigation.update({window(1)});
  navigation.update({window(1, true)});
  EXPECT_EQ(navigation.screen(), Screen::Home);
  navigation.show(1);
  EXPECT_EQ(navigation.screen(), Screen::Application);
}

TEST(Navigation, KeepsTheSwitcherOpenWhileWindowsAreClosedFromIt) {
  Navigation navigation;
  navigation.update({window(1)});
  navigation.update({window(1), window(2, true)});
  navigation.openSwitcher();
  EXPECT_EQ(navigation.screen(), Screen::Switcher);
  EXPECT_EQ(ids(navigation.running()), (std::vector<std::uint64_t>{2, 1}));
  navigation.update({window(1)});
  navigation.update({window(1, true)});
  EXPECT_EQ(navigation.screen(), Screen::Switcher);
  EXPECT_EQ(ids(navigation.running()), (std::vector<std::uint64_t>{1}));
  navigation.update({});
  EXPECT_EQ(navigation.screen(), Screen::Home);
}

TEST(Navigation, LeavesTheSwitcherForWhatItWasOpenedFrom) {
  Navigation navigation;
  navigation.openSwitcher();
  navigation.closeSwitcher();
  EXPECT_EQ(navigation.screen(), Screen::Home);
  navigation.update({window(1, true)});
  navigation.openSwitcher();
  navigation.openSwitcher();
  navigation.closeSwitcher();
  EXPECT_EQ(navigation.screen(), Screen::Application);
}

TEST(Navigation, OrdersTheRunningWindowsByUseAndLeavesDialogsOut) {
  Navigation navigation;
  navigation.update({window(1, true)});
  navigation.update({window(1), window(2, true)});
  navigation.update({window(1, true), window(2)});
  EXPECT_EQ(ids(navigation.running()), (std::vector<std::uint64_t>{1, 2}));
  navigation.update({window(1), window(2), window(3, true, 1)});
  EXPECT_EQ(ids(navigation.running()), (std::vector<std::uint64_t>{1, 2}));
  navigation.goHome();
  navigation.show(2);
  EXPECT_EQ(navigation.screen(), Screen::Application);
  EXPECT_EQ(ids(navigation.running()), (std::vector<std::uint64_t>{2, 1}));
  navigation.goHome();
  navigation.show(9);
  EXPECT_EQ(navigation.screen(), Screen::Home) << "no such window";
}

TEST(Navigation, FindsTheApplicationOfAWindow) {
  const std::vector<services::ApplicationEntry> entries = {
      {.id = "org.gnome.Calculator.desktop",
       .name = "Calculator",
       .iconName = "",
       .startupClass = ""},
      {.id = "xterm.desktop", .name = "XTerm", .iconName = "", .startupClass = "XTerm"},
      {.id = "chromium.desktop", .name = "Chromium", .iconName = "", .startupClass = ""}};
  const auto name = [&entries](const char* appId) {
    const services::ApplicationEntry* entry = findApplication(entries, appId);
    return entry ? entry->name : std::string();
  };
  EXPECT_EQ(name("org.gnome.Calculator"), "Calculator");
  EXPECT_EQ(name("XTerm"), "XTerm");
  EXPECT_EQ(name("Chromium"), "Chromium");
  EXPECT_EQ(name("org.example.Other"), "");
  EXPECT_EQ(name(""), "");
}

}  // namespace
}  // namespace veyrune::shell
