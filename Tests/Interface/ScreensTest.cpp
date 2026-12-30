// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The sample screens at the phone's size: every touch target is large enough,
// and reference images of them in both appearances are written to
// VEYRUNE_GALLERY_DIR for review.
#include "Screens.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <png.h>

#include <cstdint>
#include <string>
#include <vector>

#include "Harness.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"

namespace veyrune::ui {
namespace {

constexpr float kScale = 2.75F;

class Screens : public SceneTest {};

TEST_F(Screens, GiveEveryControlALargeEnoughTouchTarget) {
  const float minimum = Appearance::light().metrics.minTouch;
  for (Screen& screen : sampleScreens(Appearance::light())) {
    SCOPED_TRACE(screen.name);
    show(std::move(screen.root));
    int controls = 0;
    std::vector<SkRect> keys;
    for (const SemanticNode& node : scene->semantics()) {
      if (!isInteractive(node.semantics.role)) {
        continue;
      }
      SCOPED_TRACE(node.semantics.label);
      ++controls;
      EXPECT_FALSE(node.semantics.label.empty());
      EXPECT_GE(node.bounds.height(), minimum);
      if (node.semantics.role == Role::Key) {
        // Ten keys share the width; see Keyboard.h.
        EXPECT_GE(node.bounds.width(), kWidth / 10.0F - 0.01F);
        for (const SkRect& other : keys) {
          EXPECT_FALSE(SkRect::Intersects(node.bounds, other));
        }
        keys.push_back(node.bounds);
      } else {
        EXPECT_GE(node.bounds.width(), minimum);
      }
    }
    EXPECT_GT(controls, 0);
  }
}

bool writePng(const std::string& path, SkSurface& surface) {
  const int width = surface.width();
  const int height = surface.height();
  std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) *
                                   static_cast<std::size_t>(height) * 4);
  const auto info = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType);
  if (!surface.readPixels(info, pixels.data(), static_cast<std::size_t>(width) * 4, 0, 0)) {
    return false;
  }
  png_image image = {};
  image.version = PNG_IMAGE_VERSION;
  image.width = static_cast<png_uint_32>(width);
  image.height = static_cast<png_uint_32>(height);
  image.format = PNG_FORMAT_RGBA;
  return png_image_write_to_file(&image, path.c_str(), 0, pixels.data(), width * 4, nullptr) != 0;
}

TEST_F(Screens, RenderReferenceImages) {
  const char* wanted = g_getenv("VEYRUNE_GALLERY_DIR");
  const std::string directory = wanted ? wanted : testing::TempDir();
  ASSERT_EQ(g_mkdir_with_parents(directory.c_str(), 0755), 0);
  for (const Appearance& appearance : {Appearance::light(), Appearance::darkGraphite()}) {
    for (Screen& screen : sampleScreens(appearance)) {
      const std::string name = screen.name + (appearance.dark ? "-dark" : "-light");
      SCOPED_TRACE(name);
      scene = std::make_unique<Scene>(loop, appearance, std::move(screen.root));
      scene->resize({kWidth, kHeight});
      if (screen.field) {
        screen.field->focus();
      }
      settle(30);
      auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(
          static_cast<int>(kWidth * kScale), static_cast<int>(kHeight * kScale)));
      SkCanvas& canvas = *surface->getCanvas();
      canvas.clear(SK_ColorTRANSPARENT);
      canvas.scale(kScale, kScale);
      scene->paint(canvas);
      EXPECT_TRUE(writePng(directory + "/" + name + ".png", *surface));
    }
  }
}

}  // namespace
}  // namespace veyrune::ui
