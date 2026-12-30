// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Damage.h"

#include <gtest/gtest.h>

#include "include/core/SkRect.h"

namespace veyrune::graphics {
namespace {

constexpr SkISize kSize = {100, 200};

SkRegion region(int x, int y, int width, int height) {
  return SkRegion(SkIRect::MakeXYWH(x, y, width, height));
}

TEST(BufferSize, RoundsHalfAwayFromZero) {
  EXPECT_EQ(bufferSize({393, 873}, 330), SkISize::Make(1081, 2401));
  EXPECT_EQ(bufferSize({392, 872}, 330), SkISize::Make(1078, 2398));
  EXPECT_EQ(bufferSize({1, 3}, 180), SkISize::Make(2, 5));  // 1.5 and 4.5
  EXPECT_EQ(bufferSize({100, 200}, 120), kSize);
}

TEST(BufferRegion, RoundsOutwardsAndClipsToTheSurface) {
  const SkRegion pixels = toBufferRegion(region(1, 1, 1, 1), {100, 100}, {275, 275});
  EXPECT_EQ(pixels.getBounds(), SkIRect::MakeLTRB(2, 2, 6, 6));
  const SkRegion clipped = toBufferRegion(region(-5, 90, 20, 40), {100, 100}, {200, 200});
  EXPECT_EQ(clipped.getBounds(), SkIRect::MakeLTRB(0, 180, 30, 200));
  EXPECT_TRUE(toBufferRegion(region(200, 0, 5, 5), {100, 100}, {200, 200}).isEmpty());
}

TEST(DamageHistory, RepaintsEverythingWhenTheContentIsUnknown) {
  DamageHistory history;
  EXPECT_EQ(history.repaintFor(region(1, 1, 2, 2), 0, kSize).getBounds(),
            SkIRect::MakeSize(kSize));
  // Older than the recorded frames.
  EXPECT_EQ(history.repaintFor(region(1, 1, 2, 2), 3, kSize).getBounds(),
            SkIRect::MakeSize(kSize));
}

TEST(DamageHistory, AddsTheDamageOfTheFramesABufferMissed) {
  DamageHistory history;
  history.repaintFor(region(0, 0, 100, 200), 0, kSize);
  EXPECT_EQ(history.repaintFor(region(0, 0, 10, 10), 1, kSize), region(0, 0, 10, 10));
  EXPECT_EQ(history.repaintFor(region(50, 50, 10, 10), 1, kSize), region(50, 50, 10, 10));
  // Age 3 missed the two frames before this one.
  SkRegion expected = region(80, 80, 10, 10);
  expected.op(region(50, 50, 10, 10), SkRegion::kUnion_Op);
  expected.op(region(0, 0, 10, 10), SkRegion::kUnion_Op);
  EXPECT_EQ(history.repaintFor(region(80, 80, 10, 10), 3, kSize), expected);
}

TEST(DamageHistory, KeepsOnlyRecentFrames) {
  DamageHistory history;
  for (int i = 0; i < 10; ++i) {
    history.repaintFor(region(i, 0, 1, 1), 1, kSize);
  }
  const int oldest = static_cast<int>(DamageHistory::kFrames) + 1;
  EXPECT_NE(history.repaintFor(region(20, 0, 1, 1), oldest, kSize).getBounds(),
            SkIRect::MakeSize(kSize));
  EXPECT_EQ(history.repaintFor(region(21, 0, 1, 1), oldest + 1, kSize).getBounds(),
            SkIRect::MakeSize(kSize));
  history.clear();
  EXPECT_EQ(history.repaintFor(region(22, 0, 1, 1), 2, kSize).getBounds(),
            SkIRect::MakeSize(kSize));
}

}  // namespace
}  // namespace veyrune::graphics
