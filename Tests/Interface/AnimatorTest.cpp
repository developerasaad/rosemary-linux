// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Foundation/Animator.h"

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include <chrono>
#include <cmath>
#include <numbers>
#include <ostream>
#include <vector>

namespace veyrune::foundation {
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
  EXPECT_NEAR(animator.value(), 0.5F, 0.01F);
  EXPECT_FALSE(animator.advance(start + std::chrono::milliseconds(200)));
  EXPECT_EQ(animator.value(), 1);
}

TEST(Animator, FollowsTheEmphasizedPath) {
  Animator animator(0, 0.001F);
  animator.to(100, Curve::emphasized(0.6F));
  const Time start{};
  animator.advance(start);
  float previous = 0;
  for (int frame = 1; frame <= 40; ++frame) {
    animator.advance(start + std::chrono::milliseconds(16 * frame));
    EXPECT_GE(animator.value(), previous - 0.01F);
    previous = animator.value();
    // A third of the way in time, the value is already most of the way.
    if (frame == 13) {
      EXPECT_GT(animator.value(), 70.0F);
    }
  }
  EXPECT_FALSE(animator.running());
  EXPECT_EQ(animator.value(), 100.0F);
}

TEST(Animator, EasesAlongItsBezier) {
  Animator animator(0, 0.001F);
  // A deceleration: most of the way in the first half of its time.
  animator.to(100, Curve::eased(0.2F, 0.05F, 0.7F, 0.1F, 1.0F));
  Time now{std::chrono::seconds(1)};
  animator.advance(now);
  EXPECT_EQ(animator.value(), 0);
  now += std::chrono::milliseconds(100);
  animator.advance(now);
  EXPECT_GT(animator.value(), 90);
  EXPECT_LT(animator.value(), 100);
  EXPECT_GT(animator.velocity(), 0);
  now += std::chrono::milliseconds(101);
  EXPECT_FALSE(animator.advance(now));
  EXPECT_EQ(animator.value(), 100);
}

TEST(Animator, StopsWhereItIsSet) {
  Animator animator(0);
  animator.to(10, Curve::spring(0.3F, 1.0F));
  animator.set(4);
  EXPECT_FALSE(animator.running());
  EXPECT_EQ(animator.value(), 4);
  EXPECT_EQ(animator.velocity(), 0);
}

// An integer in [low, high) over the whole range at every size of RapidCheck,
// whose nominal size is 100.
rc::Gen<int> within(int low, int high) { return rc::gen::resize(100, rc::gen::inRange(low, high)); }

// A new target for a travelling value, after some frames of the travel before.
struct Retarget {
  int frames;   // shown since the previous retarget
  int frameUs;  // the time between them
  int target;
  bool flick;    // released by a finger with a velocity of its own
  int velocity;  // of that finger
  bool timed;
  int periodMs;
  int damping;  // percent

  Curve curve() const {
    const float period = static_cast<float>(periodMs) / 1000.0F;
    return timed ? Curve::timed(period)
                 : Curve::spring(period, static_cast<float>(damping) / 100.0F);
  }
};

// For the counterexample of a failing run.
std::ostream& operator<<(std::ostream& out, const Retarget& step) {
  out << step.frames << " frames of " << step.frameUs << " us, then " << step.target;
  if (step.flick) {
    out << " flicked at " << step.velocity;
  }
  return out << (step.timed ? " timed " : " spring ") << step.periodMs << " ms " << step.damping
             << '%';
}

rc::Gen<Retarget> retargets() {
  return rc::gen::build<Retarget>(rc::gen::set(&Retarget::frames, within(0, 20)),
                                  rc::gen::set(&Retarget::frameUs, within(4000, 40001)),
                                  rc::gen::set(&Retarget::target, within(-2000, 2001)),
                                  rc::gen::set(&Retarget::flick, rc::gen::arbitrary<bool>()),
                                  rc::gen::set(&Retarget::velocity, within(-5000, 5001)),
                                  rc::gen::set(&Retarget::timed, rc::gen::arbitrary<bool>()),
                                  rc::gen::set(&Retarget::periodMs, within(100, 1001)),
                                  rc::gen::set(&Retarget::damping, within(10, 101)));
}

// The frame a tenth of a millisecond after a retarget in flight continues with
// the value and velocity of the interruption: they differ from uniform motion by
// no more than the acceleration that the curve has there allows.
void checkContinues(Animator next, Time now, const Curve& curve, float epsilon) {
  constexpr auto kStep = std::chrono::microseconds(100);
  const float dt = std::chrono::duration<float>(kStep).count();
  const float value = next.value();
  const float velocity = next.velocity();
  const float distance = std::abs(value - next.target());
  const float period = curve.period.count();
  const float omega = 2 * std::numbers::pi_v<float> / period;
  const float acceleration =
      curve.kind == Curve::Kind::Timed
          ? (6 * distance + 4 * std::abs(velocity) * period) / (period * period)
          : omega * omega * distance + 2 * omega * std::abs(velocity);
  next.advance(now + kStep);
  // A spring that is as good as there stops at its target, within epsilon.
  RC_ASSERT(std::abs(next.value() - value - velocity * dt) <=
            acceleration * dt * dt + epsilon + 0.01F + 1e-6F * std::abs(value));
  RC_ASSERT(std::abs(next.velocity() - velocity) <=
            2 * acceleration * dt + 10 * epsilon + 0.5F + 1e-6F * std::abs(velocity));
}

// Feature: veyrune-system, Property 6: animations stay continuous and settle.
// **Validates: Requirements 20.4, 20.5**
TEST(Animator, StaysContinuousAndSettles) {
  int runsRetargetedInFlight = 0;
  EXPECT_TRUE(rc::check([&runsRetargetedInFlight] {
    const float epsilon = *rc::gen::element(0.01F, 0.5F);
    const int start = *within(-2000, 2001);
    const Retarget first = *retargets();
    const std::vector<Retarget> later = *rc::gen::container<std::vector<Retarget>>(retargets());

    Animator animator(static_cast<float>(start), epsilon);
    Curve curve = first.curve();
    animator.release(static_cast<float>(first.target), static_cast<float>(first.velocity), curve);
    Time now{std::chrono::seconds(1)};
    // A frame of the travel has been shown, so the next one continues from it.
    bool inFlight = false;
    bool retargetedInFlight = false;
    for (const Retarget& step : later) {
      for (int i = 0; i < step.frames; ++i) {
        now += std::chrono::microseconds(step.frameUs);
        inFlight = animator.advance(now);
      }
      const float value = animator.value();
      const float velocity = step.flick ? static_cast<float>(step.velocity) : animator.velocity();
      const auto target = static_cast<float>(step.target);
      curve = step.curve();
      if (step.flick) {
        animator.release(target, velocity, curve);
      } else {
        animator.to(target, curve);
      }
      RC_ASSERT(animator.value() == value);
      RC_ASSERT(animator.velocity() == velocity);
      RC_ASSERT(animator.target() == target);
      if (!animator.running()) {
        // Only a value that rests on its target does not travel.
        RC_ASSERT(value == target);
        RC_ASSERT(velocity == 0.0F);
        inFlight = false;
      } else if (inFlight) {
        checkContinues(animator, now, curve, epsilon);
        retargetedInFlight = retargetedInFlight || velocity != 0.0F;
      }
    }

    // The last travel ends on its target: a timed curve after its duration, a
    // spring within the ten seconds that no travel exceeds.
    const float target = animator.target();
    const auto frame = std::chrono::microseconds(*within(4000, 100001));
    const float longest = curve.kind == Curve::Kind::Timed ? curve.period.count() : 10.0F;
    const int frames = static_cast<int>(longest / std::chrono::duration<float>(frame).count()) + 2;
    for (int i = 0; i < frames && animator.running(); ++i) {
      now += frame;
      animator.advance(now);
    }
    RC_ASSERT(!animator.running());
    RC_ASSERT(animator.value() == target);
    RC_ASSERT(animator.velocity() == 0.0F);
    runsRetargetedInFlight += retargetedInFlight ? 1 : 0;
  }));
  // The property would hold vacuously if runs rarely retargeted a moving value.
  EXPECT_GE(runsRetargetedInFlight, 50);
}

}  // namespace
}  // namespace veyrune::foundation
