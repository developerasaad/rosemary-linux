// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the headless output of smoke.sh shows, read with grim.
#pragma once

#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "Foundation/Handle.h"
#include "include/core/SkColor.h"

namespace veyrune::testing_support {

// The scale of the output in sway.conf.
inline constexpr double kOutputScale = 2.75;

// The colour at a logical position.
inline SkColor outputColor(int x, int y) {
  const std::string path = std::string(g_get_tmp_dir()) + "/veyrune-smoke.ppm";
  const char* command[] = {"grim", "-t", "ppm", path.c_str(), nullptr};
  int status = 0;
  EXPECT_TRUE(g_spawn_sync(nullptr, const_cast<char**>(command), nullptr, G_SPAWN_SEARCH_PATH,
                           nullptr, nullptr, nullptr, nullptr, &status, nullptr));
  EXPECT_EQ(status, 0);
  gchar* contents = nullptr;
  gsize length = 0;
  EXPECT_TRUE(g_file_get_contents(path.c_str(), &contents, &length, nullptr));
  const foundation::GCharPtr image(contents);
  g_unlink(path.c_str());
  int width = 0;
  int height = 0;
  int header = 0;
  if (!contents || std::sscanf(contents, "P6 %d %d 255%n", &width, &height, &header) != 2) {
    ADD_FAILURE() << "no screenshot";
    return SK_ColorTRANSPARENT;
  }
  const auto column = static_cast<gsize>(x * kOutputScale);
  const auto row = static_cast<gsize>(y * kOutputScale);
  const gsize offset =
      static_cast<gsize>(header) + 1 + (row * static_cast<gsize>(width) + column) * 3;
  EXPECT_LT(offset + 2, length);
  const auto* rgb = reinterpret_cast<const unsigned char*>(contents) + offset;
  return SkColorSetRGB(rgb[0], rgb[1], rgb[2]);
}

}  // namespace veyrune::testing_support
