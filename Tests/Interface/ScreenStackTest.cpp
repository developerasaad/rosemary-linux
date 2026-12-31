// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Navigation between screens never leaves part of the stack uncovered.
#include "Interface/Toolkit/ScreenStack.h"

#include <gtest/gtest.h>

#include <memory>
#include <utility>

#include "Harness.h"

namespace veyrune::toolkit {
namespace {

class Stacks : public SceneTest {
 protected:
  ScreenStack& stack() {
    ScreenStack& added = show(std::make_unique<ScreenStack>(ScreenMotion{.shade = 0.12F}));
    added.setOnLeft([this](std::unique_ptr<View> view) { kept = std::move(view); });
    return added;
  }

  // Plays the transition between below and the deeper screen above it, and checks
  // every frame.
  void expectCovered(const ScreenStack& stack, const View& below, const View& above) {
    int frames = 0;
    while (stack.children().size() > 1 && frames < 120) {
      const float left = above.offset().x();
      const float trailing = below.offset().x();
      EXPECT_EQ(above.opacity(), 1.0F);
      EXPECT_EQ(below.opacity(), 1.0F);
      // The one below starts at or before the start and reaches the one above,
      // which reaches the end.
      EXPECT_LE(trailing, 0.0F);
      EXPECT_GE(left, 0.0F);
      EXPECT_LE(left, trailing + static_cast<float>(kWidth) + 0.01F);
      // The deeper screen is on top.
      EXPECT_EQ(stack.children().back().get(), &above);
      EXPECT_EQ(stack.children().front().get(), &below);
      settle(1);
      ++frames;
    }
    EXPECT_GT(frames, 1);
    EXPECT_EQ(stack.children().size(), 1U);
  }

  std::unique_ptr<View> kept;
};

TEST_F(Stacks, CoversItselfWhileGoingDeeperAndBack) {
  ScreenStack& screens = stack();
  View& first = screens.show(std::make_unique<View>(), Transition::None);
  settle(1);

  View& second = screens.show(std::make_unique<View>(), Transition::Forward);
  expectCovered(screens, first, second);
  EXPECT_EQ(second.offset().x(), 0.0F);
  ASSERT_EQ(kept.get(), &first);
  EXPECT_EQ(first.offset().x(), 0.0F);

  screens.show(std::move(kept), Transition::Back);
  EXPECT_EQ(screens.current(), &first);
  EXPECT_TRUE(first.enabled());
  EXPECT_FALSE(second.enabled());
  expectCovered(screens, first, second);
  EXPECT_EQ(first.offset().x(), 0.0F);
  EXPECT_EQ(kept.get(), &second);
}

TEST_F(Stacks, FinishesARunningTransitionBeforeTheNext) {
  ScreenStack& screens = stack();
  screens.show(std::make_unique<View>(), Transition::None);
  settle(1);
  View& second = screens.show(std::make_unique<View>(), Transition::Forward);
  settle(2);
  View& third = screens.show(std::make_unique<View>(), Transition::Forward);
  EXPECT_EQ(second.offset().x(), 0.0F);
  expectCovered(screens, second, third);
}

}  // namespace
}  // namespace veyrune::toolkit
