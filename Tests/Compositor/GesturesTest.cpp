// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/Gestures.h"

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <chrono>
#include <cmath>

#include "Graphics/Compositor/BackPanel.h"
#include "Graphics/Compositor/RecentsLayout.h"

namespace veyrune::graphics {
namespace {

using std::chrono::milliseconds;
using Outcome = NavigationGesture::Outcome;

// A swipe on a 392 wide display from the navigation area, in equal steps.
Outcome swipe(SkPoint by, int duration, int rest = 0) {
  NavigationGesture gesture;
  const SkPoint start = {196, 860};
  gesture.begin(start, milliseconds(0), 392);
  constexpr int kSteps = 10;
  SkPoint point = start;
  for (int step = 1; step <= kSteps; ++step) {
    const float part = static_cast<float>(step) / kSteps;
    point = {start.x() + by.x() * part, start.y() + by.y() * part};
    gesture.move(point, milliseconds(duration * step / kSteps));
  }
  return gesture.release(point, milliseconds(duration + rest));
}

TEST(Navigation, FlickUpGoesHome) { EXPECT_EQ(swipe({0, -300}, 150), Outcome::Home); }

TEST(Navigation, HoldAfterASwipeUpOpensRecents) {
  EXPECT_EQ(swipe({0, -300}, 200, 400), Outcome::Recents);

  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  gesture.move({196, 700}, milliseconds(100));
  const auto deadline = gesture.deadline();
  ASSERT_TRUE(deadline);
  EXPECT_TRUE(gesture.advance(*deadline));
  EXPECT_TRUE(gesture.held());
  EXPECT_FALSE(gesture.advance(*deadline + milliseconds(10)));
}

TEST(Navigation, SlowingDownOpensRecentsWhileTheFingerStillMoves) {
  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  gesture.move({196, 760}, milliseconds(50));
  gesture.move({196, 660}, milliseconds(100));
  gesture.move({196, 640}, milliseconds(150));
  EXPECT_FALSE(gesture.held());
  gesture.move({196, 636}, milliseconds(200));
  EXPECT_TRUE(gesture.held());
  EXPECT_EQ(gesture.release({196, 636}, milliseconds(210)), Outcome::Recents);
}

TEST(Navigation, ASteadyDragNeverHolds) {
  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  for (int step = 1; step <= 20; ++step) {
    gesture.move({196, 860 - 10.0F * static_cast<float>(step)}, milliseconds(40 * step));
    EXPECT_FALSE(gesture.held()) << step;
  }
  EXPECT_EQ(gesture.release({196, 660}, milliseconds(820)), Outcome::Home);
}

TEST(Navigation, MovingOffFastEndsAHold) {
  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  gesture.move({196, 660}, milliseconds(100));
  ASSERT_TRUE(gesture.advance(milliseconds(150)));
  gesture.move({196, 560}, milliseconds(200));
  gesture.move({196, 460}, milliseconds(250));
  gesture.move({196, 360}, milliseconds(300));
  EXPECT_FALSE(gesture.held());
  EXPECT_EQ(gesture.release({196, 260}, milliseconds(350)), Outcome::Home);
}

TEST(Navigation, ASmallSlowSwipeChangesNothing) { EXPECT_EQ(swipe({0, -20}, 400), Outcome::Stay); }

TEST(Navigation, ASidewaysSwipeSwitchesWindows) {
  EXPECT_EQ(swipe({220, -10}, 200), Outcome::Previous);
  EXPECT_EQ(swipe({-220, -10}, 200), Outcome::Next);
  EXPECT_EQ(swipe({40, 0}, 800), Outcome::Stay);
}

TEST(Navigation, AnArcThatTurnsUpwardsGoesHome) {
  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  gesture.move({216, 858}, milliseconds(20));
  EXPECT_EQ(gesture.direction(), NavigationGesture::Direction::Sideways);
  gesture.move({226, 800}, milliseconds(60));
  gesture.move({230, 700}, milliseconds(100));
  EXPECT_EQ(gesture.direction(), NavigationGesture::Direction::Up);
  EXPECT_EQ(gesture.release({231, 640}, milliseconds(130)), Outcome::Home);
}

TEST(Navigation, FlingingBackCancelsASwitch) {
  NavigationGesture gesture;
  gesture.begin({196, 860}, milliseconds(0), 392);
  gesture.move({360, 860}, milliseconds(200));
  gesture.move({330, 860}, milliseconds(400));
  gesture.move({260, 860}, milliseconds(420));
  EXPECT_EQ(gesture.release({220, 860}, milliseconds(440)), Outcome::Stay);
}

TEST(Navigation, RecentsNeedsUpwardTravel) {
  EXPECT_TRUE(rc::check([] {
    NavigationGesture gesture;
    gesture.begin({196, 860}, milliseconds(0), 392);
    int now = 0;
    bool travelled = false;
    SkPoint point = {196, 860};
    const int steps = *rc::gen::inRange(1, 20);
    for (int i = 0; i < steps; ++i) {
      point = {static_cast<float>(*rc::gen::inRange(0, 392)),
               static_cast<float>(*rc::gen::inRange(820, 872))};
      now += *rc::gen::inRange(1, 500);
      gesture.move(point, milliseconds(now));
      travelled = travelled || 860 - point.y() >= NavigationGesture::kHomeTravel;
    }
    const Outcome outcome = gesture.release(point, milliseconds(now + 500));
    RC_ASSERT(outcome != Outcome::Recents || travelled);
  }));
}

// A finger that goes down at the left edge, 2 from it and at height 400.
BackGesture fromLeft() {
  BackGesture back;
  back.begin({2, 400}, milliseconds(0), true);
  return back;
}

// Moves it to this inward travel, and this far down, at a time.
void pull(BackGesture& back, float travel, int time, float down = 0) {
  back.move({2 + travel, 400 + down}, milliseconds(time));
}

TEST(Back, ClaimsAHorizontalSwipeFromAnEdge) {
  BackGesture back = fromLeft();
  EXPECT_EQ(back.move({6, 401}, milliseconds(10)), BackGesture::State::Pending);
  EXPECT_EQ(back.move({30, 404}, milliseconds(20)), BackGesture::State::Claimed);
  EXPECT_TRUE(back.armed());
  EXPECT_TRUE(back.release(milliseconds(300)));
}

TEST(Back, TakesASlowSwipe) {
  BackGesture back = fromLeft();
  for (int step = 1; step <= 8; ++step) {
    pull(back, 3.0F * static_cast<float>(step), 40 * step);
  }
  EXPECT_TRUE(back.armed());
  EXPECT_TRUE(back.release(milliseconds(900)));
}

TEST(Back, TakesAQuickFlickShortOfTheTrigger) {
  BackGesture flick = fromLeft();
  pull(flick, 13, 25);
  EXPECT_FALSE(flick.armed());
  EXPECT_TRUE(flick.release(milliseconds(32)));
  // As far, but resting before it lifts.
  BackGesture rested = fromLeft();
  pull(rested, 13, 25);
  EXPECT_FALSE(rested.release(milliseconds(300)));
  // As fast, but not far enough to mean anything.
  BackGesture twitch = fromLeft();
  pull(twitch, 10, 8);
  EXPECT_FALSE(twitch.release(milliseconds(12)));
}

TEST(Back, IgnoresATap) {
  BackGesture back = fromLeft();
  EXPECT_FALSE(back.release(milliseconds(60)));
}

TEST(Back, StaysArmedThroughTheDriftOfALiftingFinger) {
  BackGesture back = fromLeft();
  pull(back, 17, 100);
  EXPECT_TRUE(back.armed());
  pull(back, 14, 250);
  EXPECT_TRUE(back.armed());
  EXPECT_TRUE(back.release(milliseconds(260)));
}

TEST(Back, IsGivenUpByDrawingBack) {
  BackGesture back = fromLeft();
  pull(back, 60, 100);
  pull(back, 38, 200);
  EXPECT_TRUE(back.armed());
  pull(back, 28, 300);
  EXPECT_FALSE(back.armed());
  EXPECT_FALSE(back.release(milliseconds(500)));
}

TEST(Back, ArmsAgainOnAShortMoveInwards) {
  BackGesture back = fromLeft();
  pull(back, 60, 100);
  pull(back, 20, 200);
  pull(back, 28, 300);
  EXPECT_FALSE(back.armed());
  pull(back, 34, 400);
  EXPECT_TRUE(back.armed());
  back.cancel();
  EXPECT_FALSE(back.armed());
  EXPECT_EQ(back.move({90, 400}, milliseconds(500)), BackGesture::State::Rejected);
  EXPECT_FALSE(back.release(milliseconds(510)));
}

TEST(Back, IsGivenUpByAQuickFlickBack) {
  BackGesture back = fromLeft();
  pull(back, 60, 100);
  pull(back, 56, 110);
  pull(back, 48, 120);
  pull(back, 42, 130);
  EXPECT_TRUE(back.armed());
  EXPECT_FALSE(back.release(milliseconds(132)));
}

TEST(Back, TakesNoJitterOfARestingFingerForAFlick) {
  // Short of the trigger: a fast twitch as it lifts goes nowhere.
  BackGesture near = fromLeft();
  pull(near, 13, 50);
  pull(near, 13, 600);
  pull(near, 15, 603);
  EXPECT_FALSE(near.release(milliseconds(604)));
  // Armed: nor does a twitch the other way give it up.
  BackGesture armed = fromLeft();
  pull(armed, 60, 100);
  pull(armed, 49, 200);
  pull(armed, 49, 600);
  pull(armed, 47, 604);
  EXPECT_TRUE(armed.release(milliseconds(605)));
}

TEST(Back, IsGivenUpByTurningSteeply) {
  BackGesture back = fromLeft();
  pull(back, 40, 50);
  pull(back, 40, 100, 100);
  EXPECT_FALSE(back.armed());
  pull(back, 40, 150, 70);
  EXPECT_FALSE(back.armed());
  pull(back, 40, 200, 50);
  EXPECT_TRUE(back.armed());
  pull(back, 40, 250, 100);
  EXPECT_FALSE(back.release(milliseconds(260)));
}

TEST(Back, LeavesAHeldFingerToTheClient) {
  BackGesture back = fromLeft();
  pull(back, 5, 100);
  EXPECT_FALSE(back.spent(milliseconds(399)));
  EXPECT_TRUE(back.spent(milliseconds(400)));
  EXPECT_EQ(back.move({40, 400}, milliseconds(450)), BackGesture::State::Rejected);
  EXPECT_FALSE(back.release(milliseconds(460)));
}

TEST(Back, KeepsAnotherFingerOutOnceItWasGoingBack) {
  BackGesture back = fromLeft();
  pull(back, 30, 50);
  back.cancel();
  EXPECT_FALSE(back.spent(milliseconds(900)));
}

TEST(Back, GoesBackOnlyAfterAClearMoveInwards) {
  EXPECT_TRUE(rc::check([] {
    BackGesture back = fromLeft();
    int now = 0;
    SkPoint point = {2, 400};
    const int steps = *rc::gen::inRange(1, 20);
    for (int i = 0; i < steps; ++i) {
      point = {static_cast<float>(*rc::gen::inRange(0, 120)),
               static_cast<float>(*rc::gen::inRange(300, 500))};
      now += *rc::gen::inRange(1, 60);
      back.move(point, milliseconds(now));
    }
    if (back.release(milliseconds(now + *rc::gen::inRange(1, 200)))) {
      RC_ASSERT(point.x() - 2 >= BackGesture::kTrigger / 2);
      RC_ASSERT(std::abs(point.y() - 400) <= BackGesture::kSteep * (point.x() - 2));
    }
  }));
}

TEST(BackIndicator, GrowsWithTheFingerAndComesOffTheEdgeOnceArmed) {
  const BackPanel::Shape start = BackPanel::shape(0, false);
  const BackPanel::Shape near = BackPanel::shape(BackGesture::kTrigger, false);
  const BackPanel::Shape armed = BackPanel::shape(BackGesture::kTrigger, true);
  const BackPanel::Shape far = BackPanel::shape(2000, true);
  EXPECT_EQ(start.width, 0);
  EXPECT_EQ(start.arrowAlpha, 0);
  EXPECT_GT(near.width, start.width);
  EXPECT_GT(armed.margin, near.margin);
  // Drawn further, it resists: never past the layer that it is drawn on.
  EXPECT_GT(far.width, armed.width);
  EXPECT_LT(far.margin + far.width, static_cast<float>(BackPanel::kExtent));
}

TEST(BackIndicator, StaysAboveTheFingerAndOnTheDisplay) {
  EXPECT_LT(BackPanel::centre(500, 500, 872), 500);
  EXPECT_GT(BackPanel::centre(500, 600, 872), BackPanel::centre(500, 500, 872));
  EXPECT_LT(BackPanel::centre(500, 600, 872) - BackPanel::centre(500, 500, 872), 100);
  EXPECT_GE(BackPanel::centre(10, 0, 872), 0);
  EXPECT_LE(BackPanel::centre(870, 2000, 872), 872);
}

TEST(Back, LeavesAScrollToTheClient) {
  BackGesture back;
  back.begin({390, 400}, milliseconds(0), false);
  EXPECT_EQ(back.move({386, 440}, milliseconds(20)), BackGesture::State::Rejected);
  EXPECT_EQ(back.move({300, 440}, milliseconds(40)), BackGesture::State::Rejected);
  EXPECT_FALSE(back.armed());
}

TEST(Recents, CentresTheMostRecentCardAndPagesToOlderOnes) {
  const RecentsLayout layout{.window = {392, 800}, .area = SkRect::MakeXYWH(0, 80, 392, 640)};
  EXPECT_FLOAT_EQ(layout.cardAt(0, 0).centerX(), 196);
  EXPECT_LT(layout.cardAt(1, 0).centerX(), 196);
  EXPECT_FLOAT_EQ(layout.cardAt(1, layout.scrollTo(1)).centerX(), 196);
  EXPECT_LE(layout.card().height(), 640);
  EXPECT_EQ(layout.settle(0, 500, 3), 1);
  EXPECT_EQ(layout.settle(layout.scrollTo(1), -500, 3), 0);
  EXPECT_EQ(layout.settle(layout.scrollTo(2) + 100, 0, 3), 2);
}

}  // namespace
}  // namespace veyrune::graphics
