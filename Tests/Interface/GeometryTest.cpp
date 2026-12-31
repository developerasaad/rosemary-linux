// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>

#include "Graphics/DisplayGeometry.h"

namespace veyrune::graphics {
namespace {

TEST(DisplayGeometryTest, OpeningIsRoundedOutwards) {
  const SkIRect opening = DisplayGeometry::logicalOpening(SkIRect::MakeXYWH(503, 0, 74, 93), 2.75F);
  EXPECT_EQ(opening, SkIRect::MakeLTRB(182, 0, 210, 34));
}

TEST(DisplayGeometryTest, RegionsDoNotOverlap) {
  const DisplayGeometry geometry{.size = {393, 873},
                                 .opening = SkIRect::MakeLTRB(182, 0, 210, 34),
                                 .barHeight = 44,
                                 .headerHeight = 44};
  EXPECT_EQ(geometry.statusBar(), SkIRect::MakeWH(393, 44));
  EXPECT_EQ(geometry.header(), SkIRect::MakeXYWH(0, 44, 393, 44));
  EXPECT_EQ(geometry.application(248), SkIRect::MakeLTRB(0, 88, 393, 625));
  EXPECT_EQ(geometry.keyboard(248), SkIRect::MakeXYWH(0, 625, 393, 248));
}

TEST(DisplayGeometryTest, ADeeperOpeningMakesTheBarTaller) {
  const DisplayGeometry geometry{
      .size = {393, 873}, .opening = SkIRect::MakeWH(20, 60), .barHeight = 44, .headerHeight = 44};
  EXPECT_EQ(geometry.statusBar().height(), 60);
  EXPECT_EQ(geometry.header().top(), 60);
}

}  // namespace
}  // namespace veyrune::graphics
