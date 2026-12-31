// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Label.h"

#include <string>
#include <utility>

#include "Interface/Toolkit/Typography/Text.h"

namespace veyrune::toolkit {
void Label::setText(std::string text) {
  if (text != text_) {
    text_ = std::move(text);
    invalidate();
    requestLayout();
  }
}

void Label::setColor(ColorRole color) {
  if (color != color_) {
    color_ = color;
    invalidate();
  }
}

void Label::setAlignment(TextAlignment alignment) {
  alignment_ = alignment;
  invalidate();
}

void Label::setMaxLines(int lines) {
  maxLines_ = lines;
  invalidate();
  requestLayout();
}

const TextBlock& Label::shaped(const Appearance& appearance) const {
  TextStyle style = textStyle(appearance, role_, color_);
  style.alignment = alignment_;
  style.maxLines = maxLines_;
  block_.set(text_, style);
  return block_;
}

SkSize Label::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  return shaped(appearance).measure(constraints.maxWidth);
}

void Label::paint(SkCanvas& canvas, const Appearance& appearance) const {
  shaped(appearance).paint(canvas, localBounds());
}

}  // namespace veyrune::toolkit
