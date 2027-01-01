// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <array>
#include <cstddef>
#include <optional>
#include <ostream>
#include <vector>

#include "Interface/Toolkit/Input.h"

namespace veyrune::toolkit {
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
  EXPECT_NEAR(drag.velocity(), -2083, 5);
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

TEST(Hold, AsksForTheMenuOnlyWhenLiftedWhereItWasHeld) {
  HoldRecognizer hold;
  hold.press(at(TouchPhase::Down, 10, 10, 0));
  ASSERT_TRUE(hold.hold());
  EXPECT_EQ(hold.handle(at(TouchPhase::Motion, 14, 10, 500)), HoldRecognizer::Outcome::None);
  EXPECT_EQ(hold.handle(at(TouchPhase::Up, 14, 10, 600)), HoldRecognizer::Outcome::Menu);

  // Lifted before it counts as held: a tap, which is not this recognizer's.
  hold.press(at(TouchPhase::Down, 10, 10, 1000));
  EXPECT_EQ(hold.handle(at(TouchPhase::Up, 10, 10, 1100)), HoldRecognizer::Outcome::None);
  EXPECT_FALSE(hold.hold());
}

TEST(Hold, DragsOnceHeldAndMovedAndOtherwiseLetsTheListScroll) {
  HoldRecognizer hold;
  hold.press(at(TouchPhase::Down, 10, 10, 0));
  EXPECT_EQ(hold.handle(at(TouchPhase::Motion, 10, 40, 100)), HoldRecognizer::Outcome::None);
  EXPECT_FALSE(hold.hold());

  hold.press(at(TouchPhase::Down, 10, 10, 1000));
  ASSERT_TRUE(hold.hold());
  EXPECT_EQ(hold.handle(at(TouchPhase::Motion, 10, 40, 1600)), HoldRecognizer::Outcome::Drag);
  EXPECT_EQ(hold.handle(at(TouchPhase::Up, 10, 40, 1700)), HoldRecognizer::Outcome::None);

  hold.press(at(TouchPhase::Down, 10, 10, 2000));
  ASSERT_TRUE(hold.hold());
  EXPECT_EQ(hold.handle(at(TouchPhase::Cancel, 10, 10, 2100)), HoldRecognizer::Outcome::None);
}

}  // namespace
}  // namespace veyrune::toolkit
