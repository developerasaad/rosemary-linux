// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the headless output of a test compositor shows, read with grim.
#pragma once

#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdio>
#include <string>

#include "Foundation/Handle.h"
#include "include/core/SkColor.h"

namespace veyrune::testing_support {

// The scale of the output in sway.conf.
inline constexpr double kOutputScale = 2.75;

// Pixels of the last two columns and rows that show the compositor's black, where
// no surface reached. At a scale of 2.75 the panel's size is not a whole number
// of logical pixels.
inline int uncoveredPixels(const unsigned char* rgb, int width, int height) {
  int count = 0;
  for (int row = 0; row < height; ++row) {
    for (int column = row < height - 2 ? width - 2 : 0; column < width; ++column) {
      const unsigned char* pixel = rgb + static_cast<std::size_t>(row * width + column) * 3;
      count += pixel[0] == 0 && pixel[1] == 0 && pixel[2] == 0 ? 1 : 0;
    }
  }
  return count;
}

struct Screenshot {
  foundation::GCharPtr file;
  const unsigned char* rgb = nullptr;  // row by row, in file
  int width = 0;
  int height = 0;
};

// The output, or an empty picture after a failure.
inline Screenshot screenshot() {
  const std::string path = std::string(g_get_tmp_dir()) + "/veyrune-smoke.ppm";
  const char* command[] = {"grim", "-t", "ppm", path.c_str(), nullptr};
  int status = 0;
  EXPECT_TRUE(g_spawn_sync(nullptr, const_cast<char**>(command), nullptr, G_SPAWN_SEARCH_PATH,
                           nullptr, nullptr, nullptr, nullptr, &status, nullptr));
  EXPECT_EQ(status, 0);
  gchar* contents = nullptr;
  gsize length = 0;
  EXPECT_TRUE(g_file_get_contents(path.c_str(), &contents, &length, nullptr));
  Screenshot picture{.file = foundation::GCharPtr(contents)};
  g_unlink(path.c_str());
  int header = 0;
  if (!contents ||
      std::sscanf(contents, "P6 %d %d 255%n", &picture.width, &picture.height, &header) != 2) {
    ADD_FAILURE() << "no screenshot";
    return {};
  }
  const gsize bytes = static_cast<gsize>(picture.width) * static_cast<gsize>(picture.height) * 3;
  if (static_cast<gsize>(header) + 1 + bytes > length) {
    ADD_FAILURE() << "a truncated screenshot";
    return {};
  }
  picture.rgb = reinterpret_cast<const unsigned char*>(contents) + header + 1;
  return picture;
}

// The colour at a logical position.
inline SkColor outputColor(int x, int y) {
  const Screenshot picture = screenshot();
  const auto column = static_cast<int>(x * kOutputScale);
  const auto row = static_cast<int>(y * kOutputScale);
  if (column >= picture.width || row >= picture.height) {
    ADD_FAILURE() << "outside the output";
    return SK_ColorTRANSPARENT;
  }
  const unsigned char* rgb =
      picture.rgb + static_cast<std::size_t>(row * picture.width + column) * 3;
  return SkColorSetRGB(rgb[0], rgb[1], rgb[2]);
}

// uncoveredPixels of the output, or -1 without a screenshot.
inline int outputUncoveredPixels() {
  const Screenshot picture = screenshot();
  return picture.rgb ? uncoveredPixels(picture.rgb, picture.width, picture.height) : -1;
}

}  // namespace veyrune::testing_support
