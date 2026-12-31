// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "Interface/Toolkit/Theme/Appearance.h"
#include "include/core/SkRect.h"
#include "include/core/SkSize.h"

class SkCanvas;

namespace skia::textlayout {
class Paragraph;
}

namespace veyrune::toolkit {

enum class TextAlignment { Start, Center, End };

struct TextStyle {
  TextFormat format;
  const char* family;
  SkColor color;
  TextAlignment alignment = TextAlignment::Start;
  int maxLines = 1;  // longer text ends in an ellipsis
};

// The style of a role in an appearance.
TextStyle textStyle(const Appearance& appearance, TextRole role, ColorRole color);

// A piece of shaped text. Shaping is kept until the text, style or width changes.
class TextBlock {
 public:
  TextBlock();
  TextBlock(TextBlock&&) noexcept;
  TextBlock& operator=(TextBlock&&) noexcept;
  ~TextBlock();

  void set(std::string_view text, const TextStyle& style);
  const std::string& text() const { return text_; }
  // The size the text takes within this width.
  SkSize measure(float maxWidth) const;
  // Paints within the box, vertically centred.
  void paint(SkCanvas& canvas, const SkRect& box) const;
  // Where the text before this byte offset ends, on a single unbounded line.
  float advance(std::size_t offset) const;

 private:
  void shape(float width) const;

  std::string text_;
  TextStyle style_ = {{16, 400, 0}, "Inter", 0};
  mutable std::unique_ptr<skia::textlayout::Paragraph> paragraph_;
  mutable float width_ = 0;
};

}  // namespace veyrune::toolkit
