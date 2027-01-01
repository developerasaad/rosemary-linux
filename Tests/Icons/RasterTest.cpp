// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Icons/Raster.h"

#include <gtest/gtest.h>
#include <sys/stat.h>

#include <string>

#include "Files.h"
#include "include/core/SkSize.h"

namespace veyrune::icons {
namespace {

TEST(Raster, RecoloursASymbolThroughCurrentColor) {
  const auto image = decodeIcon(kVetrio / "svg/status/wifi--full.svg", 66, SK_ColorRED);
  ASSERT_TRUE(image) << image.error().describe();
  int visible = 0;
  for (int y = 0; y < image.value()->height(); ++y) {
    for (int x = 0; x < image.value()->width(); ++x) {
      const SkColor color = colorAt(image.value(), x, y);
      if (SkColorGetA(color) == 0xFF) {
        ++visible;
        ASSERT_EQ(color, SK_ColorRED) << x << ',' << y;
      }
    }
  }
  EXPECT_GT(visible, 100);
}

TEST(Raster, LeavesAnImageWithoutATintAsItIs) {
  const TemporaryDirectory data;
  const auto image = decodeIcon(data.write("square.svg", kSquare), 32);
  ASSERT_TRUE(image) << image.error().describe();
  EXPECT_EQ(image.value()->dimensions(), SkISize::Make(32, 32));
  EXPECT_EQ(colorAt(image.value(), 16, 16), SK_ColorBLACK);
}

TEST(Raster, ScalesARasterImageDownOnly) {
  const TemporaryDirectory data;
  const auto file = data.writePng("large.png");
  const auto smaller = decodeIcon(file, 165);
  ASSERT_TRUE(smaller) << smaller.error().describe();
  EXPECT_EQ(smaller.value()->dimensions(), SkISize::Make(165, 165));
  EXPECT_FALSE(isBlank(smaller.value()));
  const auto same = decodeIcon(file, 512);
  ASSERT_TRUE(same) << same.error().describe();
  EXPECT_EQ(same.value()->dimensions(), SkISize::Make(256, 256));
}

TEST(Raster, LoadsNothingThatAVectorImageRefersTo) {
  const TemporaryDirectory data;
  data.write("square.svg", kSquare);
  data.writePng("picture.png");
  const std::string absolute = "file://" + (data.path() / "picture.png").string();
  for (const std::string& reference :
       {absolute, std::string("picture.png"), std::string("square.svg"),
        std::string("https://example.invalid/picture.png")}) {
    const auto file = data.write(
        "outside.svg",
        R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16">)"
        R"(<image width="16" height="16" href=")" +
            reference + R"("/></svg>)");
    const auto image = decodeIcon(file, 32);
    EXPECT_TRUE(!image || isBlank(image.value())) << reference;
  }
}

TEST(Raster, RefusesWhatIsNotAReasonableImageFile) {
  const TemporaryDirectory data;
  EXPECT_FALSE(decodeIcon(data.path() / "missing.png", 32));
  EXPECT_FALSE(decodeIcon(data.write("text.png", "not an image"), 32));
  EXPECT_FALSE(decodeIcon(data.write("empty.svg", ""), 32));
  EXPECT_FALSE(decodeIcon(data.write("packed.svg", "\x1f\x8b\x08"), 32));
  EXPECT_FALSE(decodeIcon(data.write("image.xpm", "static char* x[] = {};"), 32));
  EXPECT_FALSE(decodeIcon(data.write("huge.svg", std::string(kFileBytes + 1, ' ')), 32));
  std::filesystem::create_directory(data.path() / "directory.png");
  EXPECT_FALSE(decodeIcon(data.path() / "directory.png", 32));
  // Reading a pipe without a writer would block the worker.
  ASSERT_EQ(mkfifo((data.path() / "pipe.png").c_str(), 0600), 0);
  EXPECT_FALSE(decodeIcon(data.path() / "pipe.png", 32));
}

}  // namespace
}  // namespace veyrune::icons
