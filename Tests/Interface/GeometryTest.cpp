// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>

#include "Graphics/DisplayGeometry.h"

namespace veyrune::graphics {
namespace {

TEST(DisplayGeometryTest, OpeningIsRoundedOutwards) {
  const SkIRect opening = logicalOpening(SkIRect::MakeXYWH(503, 0, 74, 93), 2.75F);
  EXPECT_EQ(opening, SkIRect::MakeLTRB(182, 0, 210, 34));
}

TEST(DisplayGeometryTest, ADeeperOpeningMakesTheBarTaller) {
  EXPECT_EQ(statusBarHeight(44, SkIRect::MakeWH(20, 34)), 44);
  EXPECT_EQ(statusBarHeight(44, SkIRect::MakeWH(20, 60)), 60);
  EXPECT_EQ(statusBarHeight(44, SkIRect::MakeEmpty()), 44);
}

}  // namespace
}  // namespace veyrune::graphics
