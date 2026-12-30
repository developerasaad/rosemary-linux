// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The shell's views, touched without a compositor.
#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../Interface/Harness.h"
#include "Shell/Banner.h"
#include "Shell/Bars.h"
#include "Shell/Clock.h"
#include "Shell/ControlCenter.h"
#include "Shell/Home.h"
#include "Shell/Prompt.h"
#include "Shell/Switcher.h"

namespace veyrune::shell {
namespace {

using namespace std::chrono_literals;
using ui::TouchPhase;

// The usable area between the bars on the phone.
constexpr SkISize kScreen = {393, 817};

std::vector<services::ApplicationEntry> applications(int count) {
  std::vector<services::ApplicationEntry> entries;
  for (int i = 0; i < count; ++i) {
    const std::string number = std::to_string(i);
    entries.push_back({.id = number + ".desktop",
                       .name = "Application " + number,
                       .iconName = "",
                       .startupClass = ""});
  }
  return entries;
}

class ShellViews : public ui::SceneTest {
 protected:
  // Lets animations end and runs what they posted.
  void finish() {
    settle();
    runFor(20ms);
    settle();
  }
};

TEST_F(ShellViews, HomePagesTheApplicationsAndLaunchesTheTappedOne) {
  auto& home = show(std::make_unique<HomeScreen>(), kScreen);
  std::vector<std::string> launched;
  home.setOnLaunch([&launched](const std::string& id) { launched.push_back(id); });
  home.setApplications(applications(40));
  settle(3);
  EXPECT_EQ(home.pager().pageCount(), 2);
  ASSERT_NE(home.tile("0.desktop"), nullptr);
  tap(*home.tile("0.desktop"));
  EXPECT_EQ(launched, std::vector<std::string>{"0.desktop"});
  swipe({350, 300}, {40, 300});
  finish();
  EXPECT_EQ(home.pager().page(), 1);
  EXPECT_EQ(launched.size(), 1U) << "a swipe launches nothing";
  // An application that is removed leaves the grid.
  home.setApplications(applications(3));
  settle(3);
  EXPECT_EQ(home.pager().pageCount(), 1);
  EXPECT_EQ(home.tile("39.desktop"), nullptr);
  home.showMessage("Could not open Application 1: no such file");
  EXPECT_EQ(home.message(), "Could not open Application 1: no such file");
}

TEST_F(ShellViews, GestureBarGoesHomeOrOpensTheSwitcherWhenHeld) {
  auto& bar = show(std::make_unique<GestureBar>(), {393, 24});
  int home = 0;
  int switcher = 0;
  bar.setOnHome([&home] { ++home; });
  bar.setOnSwitcher([&switcher] { ++switcher; });
  swipe({196, 12}, {196, -200});
  EXPECT_EQ(home, 1);
  EXPECT_EQ(switcher, 0);
  swipe({100, 12}, {300, 12});
  EXPECT_EQ(home, 1) << "not upwards";
  touch(TouchPhase::Down, 196, 12);
  clock += 50ms;
  touch(TouchPhase::Motion, 196, -100);
  runFor(400ms);
  EXPECT_EQ(switcher, 1);
  clock += 400ms;
  touch(TouchPhase::Up, 196, -100);
  EXPECT_EQ(home, 1);
  EXPECT_EQ(switcher, 1);
}

TEST_F(ShellViews, StatusBarReportsAPullAndItsVelocity) {
  auto& bar = show(std::make_unique<StatusBar>(), {393, 32});
  std::vector<float> pulls;
  std::vector<float> releases;
  bar.setOnPull([&pulls](float edge) { pulls.push_back(edge); });
  bar.setOnRelease([&releases](float velocity) { releases.push_back(velocity); });
  swipe({196, 10}, {196, 432});
  ASSERT_FALSE(pulls.empty());
  EXPECT_FLOAT_EQ(pulls.back(), 400);
  ASSERT_EQ(releases.size(), 1U);
  EXPECT_GT(releases.front(), 1000);
  swipe({50, 10}, {300, 10});
  EXPECT_EQ(releases.size(), 1U) << "not downwards";
}

TEST_F(ShellViews, ControlCenterFollowsThePullAndClosesByTapOrSwipe) {
  auto& center = show(std::make_unique<ControlCenter>(), kScreen);
  int closed = 0;
  center.setOnClosed([&closed] { ++closed; });
  const float open = static_cast<float>(kScreen.height()) - ControlCenter::kBelow;
  center.pull(300);
  EXPECT_FLOAT_EQ(center.revealed(), 300) << "it follows the finger";
  center.settle(0);
  finish();
  EXPECT_FLOAT_EQ(center.revealed(), open);
  // Below the panel.
  tap(196, static_cast<float>(kScreen.height()) - 20);
  finish();
  EXPECT_FLOAT_EQ(center.revealed(), 0);
  EXPECT_EQ(closed, 1);

  // A short pull closes again, a quick one opens.
  center.pull(100);
  center.settle(0);
  finish();
  EXPECT_EQ(closed, 2);
  center.pull(100);
  center.settle(1500);
  finish();
  EXPECT_FLOAT_EQ(center.revealed(), open);
  swipe({196, 120}, {196, -200});
  finish();
  EXPECT_EQ(closed, 3);
}

TEST_F(ShellViews, ControlCenterScrollsItsNetworksAndAsksForChanges) {
  auto& center = show(std::make_unique<ControlCenter>(), kScreen);
  std::vector<std::pair<ControlCenter::ToggleId, bool>> toggled;
  std::vector<std::string> chosen;
  center.setOnToggle([&toggled](ControlCenter::ToggleId id, bool on) {
    toggled.emplace_back(id, on);
  });
  center.setOnNetwork([&chosen](const std::string& ssid) { chosen.push_back(ssid); });
  center.setToggle(ControlCenter::kWifi, Toggle{.on = true, .subtitle = "Home"});
  center.setSlider(ControlCenter::kVolume, 0.5F, true);
  std::vector<NetworkRow> networks;
  for (int i = 0; i < 12; ++i) {
    const std::string name = "Network " + std::to_string(i);
    networks.push_back({.ssid = name, .name = name, .signal = "full"});
  }
  center.setNetworks(networks, "", true);
  center.open();
  finish();
  const float open = center.revealed();

  tap(center.toggle(ControlCenter::kWifi));
  ASSERT_EQ(toggled.size(), 1U);
  EXPECT_FALSE(toggled.front().second);
  EXPECT_TRUE(center.toggle(ControlCenter::kWifi).checked()) << "until the owner says otherwise";

  ASSERT_NE(center.networkRow("Network 0"), nullptr);
  tap(*center.networkRow("Network 0"));
  EXPECT_EQ(chosen, std::vector<std::string>{"Network 0"});
  const SkPoint list = center.list().originInSurface();
  swipe({196, list.y() + center.list().size().height() - 10}, {196, list.y() + 10});
  finish();
  EXPECT_GT(center.list().scrollOffset(), 0);
  EXPECT_FLOAT_EQ(center.revealed(), open) << "the list took the drag";
}

TEST_F(ShellViews, SwitcherSelectsClosesAndLeaves) {
  auto& switcher = show(std::make_unique<Switcher>(), kScreen);
  std::vector<std::uint64_t> selected;
  std::vector<std::uint64_t> closed;
  int left = 0;
  switcher.setOnSelect([&selected](std::uint64_t id) { selected.push_back(id); });
  switcher.setOnClose([&closed](std::uint64_t id) { closed.push_back(id); });
  switcher.setOnLeave([&left] { ++left; });
  switcher.setTasks({{.id = 1, .title = "Terminal"}, {.id = 2, .title = "Browser"}});
  settle(3);
  ASSERT_NE(switcher.card(1), nullptr);
  tap(*switcher.card(1));
  EXPECT_EQ(selected, std::vector<std::uint64_t>{1});
  tap(196, 20);
  EXPECT_EQ(left, 1);
  const SkPoint card = switcher.card(1)->originInSurface();
  swipe({card.x() + 100, card.y() + 200}, {card.x() + 100, card.y() - 100});
  finish();
  EXPECT_EQ(closed, std::vector<std::uint64_t>{1});
  EXPECT_EQ(selected.size(), 1U);
  switcher.setTasks({});
  settle(3);
  EXPECT_EQ(switcher.card(2), nullptr);
}

TEST_F(ShellViews, PromptSubmitsWhatWasTyped) {
  auto& prompt = show(std::make_unique<Prompt>(PromptContent{.title = "Join \u201cCafe\u201d",
                                                            .field = "Password",
                                                            .confirm = "Join"}),
                      {393, 500});
  int submitted = 0;
  int cancelled = 0;
  prompt.setOnSubmit([&submitted] { ++submitted; });
  prompt.setOnCancel([&cancelled] { ++cancelled; });
  settle(2);
  prompt.field().focus();
  ASSERT_TRUE(output.textInput) << "which raises the on-screen keyboard";
  EXPECT_TRUE(output.textInput->password);
  ui::KeyEvent typed;
  typed.pressed = true;
  typed.text = "secret";
  scene->key(typed);
  ui::KeyEvent enter;
  enter.pressed = true;
  enter.keysym = XKB_KEY_Return;
  scene->key(enter);
  EXPECT_EQ(submitted, 1);
  EXPECT_EQ(prompt.takeInput(), "secret");
  EXPECT_TRUE(prompt.field().text().empty());
  prompt.setBusy(true);
  scene->key(enter);
  tap(prompt.confirm());
  EXPECT_EQ(submitted, 1);
  prompt.showError("Authentication failed");
  settle(3);
  tap(prompt.cancel());
  EXPECT_EQ(cancelled, 1);
}

TEST_F(ShellViews, BannerOpensRunsActionsAndIsSwipedAway) {
  auto banner = std::make_unique<Banner>();
  services::Notification notification;
  notification.id = 1;
  notification.summary = "Download finished";
  notification.body = "The file is in your Downloads folder.";
  notification.actions = {{.key = "default", .label = "Open"}, {.key = "show", .label = "Show"}};
  banner->setNotification(notification);
  const auto height = static_cast<int>(banner->height());
  auto& shown = show(std::move(banner), {393, height});
  int opened = 0;
  int dismissed = 0;
  std::vector<std::string> actions;
  shown.setOnOpen([&opened] { ++opened; });
  shown.setOnDismiss([&dismissed] { ++dismissed; });
  shown.setOnAction([&actions](const std::string& key) { actions.push_back(key); });
  settle(2);
  tap(196, 30);
  EXPECT_EQ(opened, 1);
  for (const ui::SemanticNode& node : scene->semantics()) {
    if (node.semantics.role == ui::Role::Button) {
      EXPECT_EQ(node.semantics.label, "Show");
      tap(node.bounds.centerX(), node.bounds.centerY());
    }
  }
  EXPECT_EQ(actions, std::vector<std::string>{"show"});
  swipe({196, 40}, {196, -120});
  finish();
  EXPECT_EQ(dismissed, 1);
  EXPECT_EQ(opened, 1);
}

TEST(Clock, TellsTheTimeAtOnceAndWhenTheZoneChanges) {
  foundation::MainLoop loop;
  const std::string zone = testing::TempDir() + "veyrune-zone";
  std::ofstream(zone) << "first";
  int told = 0;
  const Clock clock(loop, [&told](const std::tm&) { ++told; }, zone);
  EXPECT_EQ(told, 1);
  std::ofstream(zone + ".new") << "second";
  ASSERT_EQ(g_rename((zone + ".new").c_str(), zone.c_str()), 0);
  const auto end = std::chrono::steady_clock::now() + 5s;
  while (told < 2 && std::chrono::steady_clock::now() < end) {
    const auto tick = loop.after(10ms, [] {});
    g_main_context_iteration(loop.context(), TRUE);
  }
  EXPECT_GE(told, 2);
}

}  // namespace
}  // namespace veyrune::shell
