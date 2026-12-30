// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Gestures.h"

#include <gtest/gtest.h>

namespace veyrune::ui {
namespace {

TouchEvent at(TouchPhase phase, float x, float y, int milliseconds, int id = 0) {
  return {phase, id, {x, y}, Millis(milliseconds)};
}

TEST(Tap, IsATouchThatDoesNotMove) {
  TapRecognizer tap;
  EXPECT_FALSE(tap.handle(at(TouchPhase::Down, 10, 10, 0)));
  EXPECT_FALSE(tap.handle(at(TouchPhase::Motion, 14, 12, 20)));
  EXPECT_TRUE(tap.handle(at(TouchPhase::Up, 14, 12, 40)));
  tap.handle(at(TouchPhase::Down, 10, 10, 100));
  tap.handle(at(TouchPhase::Motion, 60, 10, 120));
  EXPECT_FALSE(tap.handle(at(TouchPhase::Up, 10, 10, 140)));
}

TEST(Drag, ReportsTheTravelAndVelocityAlongItsAxis) {
  DragRecognizer drag(Axis::Horizontal);
  drag.handle(at(TouchPhase::Down, 200, 100, 0));
  EXPECT_EQ(drag.handle(at(TouchPhase::Motion, 180, 102, 16)), DragRecognizer::State::Dragging);
  drag.handle(at(TouchPhase::Motion, 140, 103, 32));
  EXPECT_EQ(drag.translation(), -40);
  EXPECT_EQ(drag.handle(at(TouchPhase::Up, 100, 103, 48)), DragRecognizer::State::Finished);
  EXPECT_NEAR(double{drag.velocity()}, -2083.3, 5);
}

TEST(Drag, LeavesTheOtherAxisAndDirectionAlone) {
  DragRecognizer sideways(Axis::Horizontal);
  sideways.handle(at(TouchPhase::Down, 0, 0, 0));
  EXPECT_EQ(sideways.handle(at(TouchPhase::Motion, 3, 30, 16)), DragRecognizer::State::Failed);
  DragRecognizer upwards(Axis::Vertical, 8, -1);
  upwards.handle(at(TouchPhase::Down, 0, 100, 0));
  EXPECT_EQ(upwards.handle(at(TouchPhase::Motion, 0, 130, 16)), DragRecognizer::State::Failed);
}

TEST(Drag, HasNoVelocityAfterTheFingerRested) {
  DragRecognizer drag(Axis::Vertical);
  drag.handle(at(TouchPhase::Down, 0, 300, 0));
  drag.handle(at(TouchPhase::Motion, 0, 200, 16));
  drag.handle(at(TouchPhase::Up, 0, 200, 400));
  EXPECT_EQ(drag.velocity(), 0);
}

TEST(LongPress, FiresOnceAtItsDeadline) {
  LongPressRecognizer press(Millis(500));
  press.handle(at(TouchPhase::Down, 5, 5, 100));
  ASSERT_EQ(press.deadline(), Millis(600));
  EXPECT_FALSE(press.advance(Millis(599)));
  EXPECT_TRUE(press.advance(Millis(600)));
  EXPECT_FALSE(press.advance(Millis(700)));
  press.handle(at(TouchPhase::Down, 5, 5, 1000));
  press.handle(at(TouchPhase::Motion, 50, 5, 1100));
  EXPECT_FALSE(press.deadline());
}

EdgeSwipeRecognizer bottomEdge() { return EdgeSwipeRecognizer({.edgeTop = 0}); }

TEST(EdgeSwipe, GoesHomeWhenLiftedPastTheThreshold) {
  auto edge = bottomEdge();
  edge.handle(at(TouchPhase::Down, 200, 10, 0));
  EXPECT_EQ(edge.handle(at(TouchPhase::Motion, 200, -60, 30)), EdgeSwipe::None);
  EXPECT_EQ(edge.travel(), 70);
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, -90, 60)), EdgeSwipe::Home);
}

TEST(EdgeSwipe, OpensTheSwitcherWhenHeld) {
  auto edge = bottomEdge();
  edge.handle(at(TouchPhase::Down, 200, 10, 0));
  edge.handle(at(TouchPhase::Motion, 200, -100, 50));
  ASSERT_EQ(edge.deadline(), Millis(270));
  EXPECT_EQ(edge.advance(Millis(269)), EdgeSwipe::None);
  EXPECT_EQ(edge.advance(Millis(270)), EdgeSwipe::Switcher);
  // The touch has had its result.
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, -100, 300)), EdgeSwipe::None);
}

TEST(EdgeSwipe, IgnoresOtherTouches) {
  EdgeSwipeRecognizer edge({.edgeTop = 800});
  edge.handle(at(TouchPhase::Down, 200, 700, 0));
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, 500, 30)), EdgeSwipe::None);
  edge.handle(at(TouchPhase::Down, 200, 850, 100));
  EXPECT_EQ(edge.handle(at(TouchPhase::Up, 200, 830, 130)), EdgeSwipe::None);
  edge.handle(at(TouchPhase::Down, 200, 850, 200));
  EXPECT_EQ(edge.handle(at(TouchPhase::Cancel, 200, 600, 0)), EdgeSwipe::None);
}

}  // namespace
}  // namespace veyrune::ui
