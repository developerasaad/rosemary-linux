// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <utility>

#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

class SkCanvas;

namespace veyrune::toolkit {

class Label : public View {
 public:
  explicit Label(std::string text, TextRole role = TextRole::Body,
                 ColorRole color = ColorRole::TextPrimary)
      : text_(std::move(text)), role_(role), color_(color) {}

  const std::string& text() const { return text_; }
  void setText(std::string text);
  void setColor(ColorRole color);
  void setAlignment(TextAlignment alignment);
  void setMaxLines(int lines);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Text, .label = text_}; }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  const TextBlock& shaped(const Appearance& appearance) const;

  std::string text_;
  TextRole role_;
  ColorRole color_;
  TextAlignment alignment_ = TextAlignment::Start;
  int maxLines_ = 1;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit
