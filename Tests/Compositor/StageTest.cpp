// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Graphics/Compositor/Stage.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace veyrune::graphics {
namespace {

// The messages that tell home which icons to leave out.
struct Messages {
  std::vector<std::pair<std::string, bool>> sent;
  std::uint32_t serial = 0;

  Stage::Source source() {
    Stage::Source made;
    made.hideIcon = [this](const std::string& icon, bool hidden) {
      sent.emplace_back(icon, hidden);
      return ++serial;
    };
    return made;
  }
};

using Sent = std::vector<std::pair<std::string, bool>>;

TEST(StageSplash, TheIconGivesWayToTheSurfaceAsItGrowsUnlessItWaits) {
  // At the size of a tile the icon is whole; long before the display it is gone.
  EXPECT_EQ(Stage::iconOpacity(48, 392, 1, 0), 1);
  EXPECT_EQ(Stage::iconOpacity(392, 392, 1, 0), 0);
  EXPECT_EQ(Stage::iconOpacity(300, 392, 1, 0), 0);
  EXPECT_EQ(Stage::iconOpacity(392, 392, 1, 1), 1);
  EXPECT_EQ(Stage::iconOpacity(48, 392, 0, 1), 0);
}

TEST(StageIcons, AnIconIsHiddenOnceAndShownWhenNothingStandsForIt) {
  Messages messages;
  Stage stage(messages.source());
  stage.set(1, "one", {.rect = SkRect::MakeWH(48, 48)});
  stage.set(2, "one", {.rect = SkRect::MakeWH(48, 48)});

  stage.linkIcon(1, "one");
  stage.linkIcon(2, "one");
  EXPECT_EQ(messages.sent, (Sent{{"one", true}}));

  stage.unlinkIcon(1);
  EXPECT_EQ(messages.sent.size(), 1U);
  stage.remove(2);
  EXPECT_EQ(messages.sent, (Sent{{"one", true}, {"one", false}}));
}

TEST(StageIcons, AnArrivedItemStaysUntilHomeShowsTheIcon) {
  Messages messages;
  Stage stage(messages.source());
  stage.set(1, "one", {.rect = SkRect::MakeWH(48, 48)});
  stage.linkIcon(1, "one");

  EXPECT_TRUE(stage.handOver(1));
  EXPECT_EQ(messages.sent, (Sent{{"one", true}, {"one", false}}));
  const std::uint32_t shown = messages.serial;
  EXPECT_TRUE(stage.has(1));
  EXPECT_TRUE(stage.ids().empty());

  stage.handedOver(shown - 1);
  EXPECT_TRUE(stage.has(1));
  stage.handedOver(shown);
  EXPECT_FALSE(stage.has(1));
}

TEST(StageIcons, AnItemUsedAgainIsNoLongerHandedOver) {
  Messages messages;
  Stage stage(messages.source());
  stage.set(1, "one", {.rect = SkRect::MakeWH(48, 48)});
  stage.linkIcon(1, "one");
  ASSERT_TRUE(stage.handOver(1));

  stage.linkIcon(1, "one");
  EXPECT_EQ(messages.sent.back(), (std::pair<std::string, bool>{"one", true}));
  stage.handedOver(messages.serial);
  EXPECT_TRUE(stage.has(1));
}

TEST(StageIcons, AnItemWithoutAnIconGoesAtOnce) {
  Messages messages;
  Stage stage(messages.source());
  stage.set(1, "one", {.rect = SkRect::MakeWH(48, 48)});

  EXPECT_FALSE(stage.handOver(1));
  EXPECT_FALSE(stage.has(1));
  EXPECT_TRUE(messages.sent.empty());
}

}  // namespace
}  // namespace veyrune::graphics
