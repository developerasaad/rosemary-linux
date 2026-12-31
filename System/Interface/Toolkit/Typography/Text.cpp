// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Toolkit/Typography/Text.h"

#include <algorithm>
#include <cmath>

#include "include/core/SkCanvas.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkString.h"
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skunicode/include/SkUnicode_icu.h"

namespace veyrune::toolkit {
namespace {

namespace paragraph = skia::textlayout;

constexpr float kUnbounded = 100000;

// The system's fonts through fontconfig, with fallback for other scripts.
const sk_sp<paragraph::FontCollection>& fonts() {
  static const sk_sp<paragraph::FontCollection> collection = [] {
    auto result = sk_make_sp<paragraph::FontCollection>();
    result->setDefaultFontManager(SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType()));
    return result;
  }();
  return collection;
}

const sk_sp<SkUnicode>& unicode() {
  static const sk_sp<SkUnicode> instance = SkUnicodes::ICU::Make();
  return instance;
}

bool same(const TextStyle& a, const TextStyle& b) {
  return a.format.size == b.format.size && a.format.weight == b.format.weight &&
         a.format.tracking == b.format.tracking && a.color == b.color &&
         a.alignment == b.alignment && a.maxLines == b.maxLines &&
         std::string_view(a.family) == b.family;
}

// The offset in UTF-16 code units, which the paragraph counts in.
unsigned utf16Offset(std::string_view text, std::size_t offset) {
  unsigned units = 0;
  for (std::size_t i = 0; i < std::min(offset, text.size()); ++i) {
    const auto byte = static_cast<unsigned char>(text[i]);
    if ((byte & 0xC0) != 0x80) {
      units += byte >= 0xF0 ? 2 : 1;
    }
  }
  return units;
}

}  // namespace

TextStyle textStyle(const Appearance& appearance, TextRole role, ColorRole color) {
  return {appearance.format(role), appearance.text.family, appearance.color(color)};
}

TextBlock::TextBlock() = default;
TextBlock::TextBlock(TextBlock&&) noexcept = default;
TextBlock& TextBlock::operator=(TextBlock&&) noexcept = default;
TextBlock::~TextBlock() = default;

void TextBlock::set(std::string_view text, const TextStyle& style) {
  if (paragraph_ && text == text_ && same(style, style_)) {
    return;
  }
  text_ = text;
  style_ = style;
  paragraph_.reset();
}

void TextBlock::shape(float width) const {
  if (!paragraph_) {
    paragraph::TextStyle glyphs;
    glyphs.setColor(style_.color);
    glyphs.setFontSize(style_.format.size);
    glyphs.setFontStyle(
        SkFontStyle(style_.format.weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
    glyphs.setFontFamilies({SkString(style_.family)});
    glyphs.setLetterSpacing(style_.format.tracking);
    paragraph::ParagraphStyle block;
    block.setTextStyle(glyphs);
    block.setMaxLines(static_cast<std::size_t>(std::max(style_.maxLines, 1)));
    block.setEllipsis(std::u16string(u"\u2026"));
    block.setTextAlign(style_.alignment == TextAlignment::Center ? paragraph::TextAlign::kCenter
                       : style_.alignment == TextAlignment::End  ? paragraph::TextAlign::kRight
                                                                 : paragraph::TextAlign::kLeft);
    auto builder = paragraph::ParagraphBuilder::make(block, fonts(), unicode());
    builder->pushStyle(glyphs);
    builder->addText(text_.data(), text_.size());
    paragraph_ = builder->Build();
    width_ = -1;
  }
  if (width != width_) {
    width_ = width;
    paragraph_->layout(width);
  }
}

SkSize TextBlock::measure(float maxWidth) const {
  const float limit = std::min(maxWidth, kUnbounded);
  shape(limit);
  return {std::min(std::ceil(paragraph_->getMaxIntrinsicWidth()), limit),
          std::ceil(paragraph_->getHeight())};
}

void TextBlock::paint(SkCanvas& canvas, const SkRect& box) const {
  if (text_.empty() || box.isEmpty()) {
    return;
  }
  shape(box.width());
  const float y = box.y() + (box.height() - paragraph_->getHeight()) / 2;
  paragraph_->paint(&canvas, box.x(), std::round(y));
}

float TextBlock::advance(std::size_t offset) const {
  const unsigned end = utf16Offset(text_, offset);
  if (end == 0) {
    return 0;
  }
  shape(kUnbounded);
  const auto boxes = paragraph_->getRectsForRange(0, end, paragraph::RectHeightStyle::kTight,
                                                  paragraph::RectWidthStyle::kTight);
  float right = 0;
  for (const auto& box : boxes) {
    right = std::max(right, box.rect.right());
  }
  return right;
}

}  // namespace veyrune::toolkit
