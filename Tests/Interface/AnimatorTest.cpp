// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Animator.h"

#include <gtest/gtest.h>

#include <chrono>

namespace veyrune::ui {
namespace {

constexpr auto kFrame = std::chrono::microseconds(16667);

// The frames until the animator rests, at most ten seconds of them.
int settle(Animator& animator, Time& now) {
  int frames = 0;
  while (animator.running() && frames < 600) {
    now += kFrame;
    animator.advance(now);
    ++frames;
  }
  return frames;
}

TEST(Animator, SpringsToItsTarget) {
  Animator animator(0);
  animator.to(300, Curve::spring(0.35F, 0.85F));
  Time now{std::chrono::seconds(1)};
  animator.advance(now);
  EXPECT_EQ(animator.value(), 0);
  const int frames = settle(animator, now);
  EXPECT_LT(frames, 120);
  EXPECT_EQ(animator.value(), 300);
  EXPECT_EQ(animator.velocity(), 0);
}

TEST(Animator, ContinuesFromWhereItIsInterrupted) {
  Animator animator(0);
  const Curve curve = Curve::spring(0.4F, 1.0F);
  animator.to(400, curve);
  Time now{std::chrono::seconds(1)};
  for (int i = 0; i < 8; ++i) {
    animator.advance(now);
    now += kFrame;
  }
  const float value = animator.value();
  const float velocity = animator.velocity();
  ASSERT_GT(velocity, 0);
  animator.to(0, curve);
  EXPECT_EQ(animator.value(), value);
  EXPECT_EQ(animator.velocity(), velocity);
  // The next frame goes on in the old direction before it turns back.
  animator.advance(now);
  EXPECT_GT(animator.value(), value);
  settle(animator, now);
  EXPECT_EQ(animator.value(), 0);
}

TEST(Animator, StartsWithTheVelocityOfAReleasedFinger) {
  Animator animator(100);
  animator.release(100, -800, Curve::spring(0.4F, 1.0F));
  ASSERT_TRUE(animator.running());
  Time now{std::chrono::seconds(1)};
  animator.advance(now);
  animator.advance(now + kFrame);
  EXPECT_LT(animator.value(), 100);
  settle(animator, now);
  EXPECT_EQ(animator.value(), 100);
}

TEST(Animator, FinishesATimedCurveOnTime) {
  Animator animator(0, 0.01F);
  animator.to(1, Curve::timed(0.2F));
  const Time start{std::chrono::seconds(1)};
  animator.advance(start);
  EXPECT_TRUE(animator.advance(start + std::chrono::milliseconds(100)));
  EXPECT_NEAR(double{animator.value()}, 0.5, 0.01);
  EXPECT_FALSE(animator.advance(start + std::chrono::milliseconds(200)));
  EXPECT_EQ(animator.value(), 1);
}

TEST(Animator, StopsWhereItIsSet) {
  Animator animator(0);
  animator.to(10, Curve::spring(0.3F, 1.0F));
  animator.set(4);
  EXPECT_FALSE(animator.running());
  EXPECT_EQ(animator.value(), 4);
  EXPECT_EQ(animator.velocity(), 0);
}

}  // namespace
}  // namespace veyrune::ui
