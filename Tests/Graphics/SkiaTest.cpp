// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The pinned Skia build provides what the interface needs from it: text shaped
// with system fonts and decoding of the system's image codecs.
#include <gtest/gtest.h>

#include <cstdint>

#include "include/codec/SkCodec.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkString.h"
#include "include/core/SkSurface.h"
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skunicode/include/SkUnicode_icu.h"

namespace {

TEST(Skia, ShapesTextWithSystemFonts) {
  auto fonts = sk_make_sp<skia::textlayout::FontCollection>();
  fonts->setDefaultFontManager(SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType()));
  skia::textlayout::TextStyle style;
  style.setColor(SK_ColorBLACK);
  style.setFontSize(20);
  style.setFontFamilies({SkString("Inter")});
  auto builder = skia::textlayout::ParagraphBuilder::make(skia::textlayout::ParagraphStyle(), fonts,
                                                          SkUnicodes::ICU::Make());
  ASSERT_TRUE(builder);
  builder->pushStyle(style);
  builder->addText("Veyrune \xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d");  // Latin and Hebrew
  auto paragraph = builder->Build();
  paragraph->layout(300);
  EXPECT_GT(paragraph->getMaxIntrinsicWidth(), 50.0F);

  auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(300, 40));
  surface->getCanvas()->clear(SK_ColorWHITE);
  paragraph->paint(surface->getCanvas(), 0, 0);
  SkPixmap pixels;
  ASSERT_TRUE(surface->peekPixels(&pixels));
  int dark = 0;
  for (int y = 0; y < pixels.height(); ++y) {
    for (int x = 0; x < pixels.width(); ++x) {
      dark += SkColorGetR(pixels.getColor(x, y)) < 128 ? 1 : 0;
    }
  }
  EXPECT_GT(dark, 50);
}

TEST(Skia, DecodesPng) {
  // Two pixels, red and blue.
  static const std::uint8_t png[] = {
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
      0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
      0x00, 0x7b, 0x40, 0xe8, 0xdd, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
      0x9c, 0x63, 0xf8, 0xcf, 0x00, 0x04, 0xff, 0x01, 0x07, 0x00, 0x01, 0xff, 0xe2, 0x23,
      0x9e, 0x59, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
  auto codec = SkCodec::MakeFromData(SkData::MakeWithoutCopy(png, sizeof(png)));
  ASSERT_TRUE(codec);
  EXPECT_EQ(codec->dimensions(), SkISize::Make(2, 1));
  auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(2, 1));
  SkPixmap pixels;
  ASSERT_TRUE(surface->peekPixels(&pixels));
  ASSERT_EQ(codec->getPixels(pixels), SkCodec::kSuccess);
  EXPECT_EQ(pixels.getColor(0, 0), SK_ColorRED);
  EXPECT_EQ(pixels.getColor(1, 0), SK_ColorBLUE);
}

}  // namespace
