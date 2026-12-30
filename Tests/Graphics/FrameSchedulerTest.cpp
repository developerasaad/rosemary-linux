// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/FrameScheduler.h"

#include <gtest/gtest.h>

namespace veyrune::graphics {
namespace {

TEST(FrameScheduler, DrawsNothingBeforeItHasASize) {
  FrameScheduler scheduler;
  scheduler.damage(SkIRect::MakeWH(10, 10));
  EXPECT_FALSE(scheduler.ready());
  scheduler.resize({100, 100});
  EXPECT_TRUE(scheduler.ready());
  EXPECT_EQ(scheduler.takeDamage().getBounds(), SkIRect::MakeWH(100, 100));
  EXPECT_FALSE(scheduler.ready());
}

TEST(FrameScheduler, IdlesWithoutDamageOrAnimation) {
  FrameScheduler scheduler;
  scheduler.resize({100, 100});
  scheduler.takeDamage();
  scheduler.waitForFrame();
  scheduler.frameDone();
  EXPECT_FALSE(scheduler.ready());
  scheduler.damage(SkIRect::MakeXYWH(200, 200, 10, 10));  // outside
  EXPECT_FALSE(scheduler.ready());
}

TEST(FrameScheduler, AccumulatesDamageUntilTheFrameCallback) {
  FrameScheduler scheduler;
  scheduler.resize({100, 100});
  scheduler.takeDamage();
  scheduler.waitForFrame();
  scheduler.damage(SkIRect::MakeXYWH(0, 0, 10, 10));
  scheduler.damage(SkIRect::MakeXYWH(90, 90, 20, 20));
  EXPECT_FALSE(scheduler.ready());
  scheduler.frameDone();
  EXPECT_TRUE(scheduler.ready());
  SkRegion expected(SkIRect::MakeXYWH(0, 0, 10, 10));
  expected.op(SkIRect::MakeLTRB(90, 90, 100, 100), SkRegion::kUnion_Op);
  EXPECT_EQ(scheduler.takeDamage(), expected);
}

TEST(FrameScheduler, DrawsForAnimationWithoutDamage) {
  FrameScheduler scheduler;
  scheduler.resize({100, 100});
  scheduler.takeDamage();
  scheduler.requestFrame();
  EXPECT_TRUE(scheduler.ready());
  EXPECT_FALSE(scheduler.damaged());
  scheduler.takeFrameRequest();
  EXPECT_FALSE(scheduler.ready());
}

TEST(FrameScheduler, BoundsComplexDamageByItsBoundingBox) {
  FrameScheduler scheduler;
  scheduler.resize({1000, 1000});
  scheduler.takeDamage();
  for (int i = 0; i < 200; ++i) {
    scheduler.damage(SkIRect::MakeXYWH(i * 4, i * 4, 2, 2));
  }
  const SkRegion damage = scheduler.takeDamage();
  EXPECT_LE(damage.computeRegionComplexity(), 64);
  EXPECT_TRUE(damage.contains(SkIRect::MakeXYWH(796, 796, 2, 2)));
}

TEST(FrameScheduler, ForgetsDamageWhenUnmapped) {
  FrameScheduler scheduler;
  scheduler.resize({100, 100});
  scheduler.resize(SkISize::MakeEmpty());
  EXPECT_FALSE(scheduler.damaged());
  EXPECT_FALSE(scheduler.ready());
}

}  // namespace
}  // namespace veyrune::graphics
