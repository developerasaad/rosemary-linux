// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include <gtest/gtest.h>

#include <memory>

#include "Harness.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::toolkit {
namespace {

class Layout : public SceneTest {};

View& fixed(View& parent, float width, float height) {
  View& view = parent.emplace<View>();
  view.setPreferredSize({width, height});
  return view;
}

TEST_F(Layout, SharesALineBetweenFixedAndFlexibleChildren) {
  Linear& column =
      show(std::make_unique<Linear>(Axis::Vertical, 10.0F, Insets::all(20)), {200, 500});
  View& top = fixed(column, 0, 100);
  View& middle = column.emplace<View>();
  middle.setFlex(1);
  View& bottom = fixed(column, 50, 40);
  bottom.setAlign(Align::Center, Align::Stretch);
  View& hidden = fixed(column, 0, 1000);
  hidden.setVisible(false);
  scene->resize({200, 500});
  EXPECT_EQ(top.bounds(), SkRect::MakeXYWH(20, 20, 160, 100));
  EXPECT_EQ(middle.bounds(), SkRect::MakeXYWH(20, 130, 160, 300));
  EXPECT_EQ(bottom.bounds(), SkRect::MakeXYWH(75, 440, 50, 40));
}

TEST_F(Layout, PlacesGridCellsInRows) {
  auto root = std::make_unique<Grid>(4, 100.0F, 8.0F, Insets::all(16));
  for (int i = 0; i < 6; ++i) {
    root->emplace<View>();
  }
  Grid& grid = show(std::move(root), {393, 800});
  const float cell = (393 - 32 - 3 * 8) / 4.0F;
  EXPECT_EQ(grid.children()[0]->bounds(), SkRect::MakeXYWH(16, 16, cell, 100));
  EXPECT_FLOAT_EQ(grid.children()[5]->bounds().x(), 16 + cell + 8);
  EXPECT_FLOAT_EQ(grid.children()[5]->bounds().y(), 124);
  EXPECT_EQ(grid.capacity({393, 800}), 28);
}

TEST_F(Layout, AlignsOverlaidChildren) {
  Overlay& overlay = show(std::make_unique<Overlay>(Insets::all(10)), {100, 100});
  View& corner = fixed(overlay, 20, 30);
  corner.setAlign(Align::End, Align::End);
  View& full = overlay.emplace<View>();
  scene->resize({100, 100});
  EXPECT_EQ(corner.bounds(), SkRect::MakeXYWH(70, 60, 20, 30));
  EXPECT_EQ(full.bounds(), SkRect::MakeXYWH(10, 10, 80, 80));
}

}  // namespace
}  // namespace veyrune::toolkit
