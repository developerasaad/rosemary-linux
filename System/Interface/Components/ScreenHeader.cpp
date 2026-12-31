// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/ScreenHeader.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

float widthOf(const Constraints& constraints) {
  return std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
}

}  // namespace

ScreenHeader::ScreenHeader(std::string title, std::function<void()> back)
    : Linear(Axis::Horizontal, 4, Insets::symmetric(8, 6)) {
  if (back) {
    GlyphButton& button = emplace<GlyphButton>(Glyph::Back, "Back");
    button.setAlign(Align::Start, Align::Center);
    button.setOnClick(std::move(back));
  } else {
    View& space = emplace<View>();
    space.setPreferredSize({8, 8});
  }
  Label& label = emplace<Label>(std::move(title), TextRole::Title);
  label.setFlex(1);
  label.setAlign(Align::Stretch, Align::Center);
}

SkSize ScreenHeader::onMeasure(const Constraints& constraints, const Appearance&) {
  return {widthOf(constraints), kHeight};
}

void SectionHeader::paint(SkCanvas& canvas, const Appearance& appearance) const {
  canvas.save();
  canvas.translate(16, 6);
  Label::paint(canvas, appearance);
  canvas.restore();
}

SkSize SectionHeader::onMeasure(const Constraints& constraints, const Appearance&) {
  return {widthOf(constraints), 36};
}

ListScreen::ListScreen(std::string title, std::function<void()> back, float topInset)
    : Panel(ColorRole::Background, 0, {0, topInset, 0, 0}) {
  Linear& column = emplace<Linear>(Axis::Vertical);
  // A first screen without a title has no header: the application's header names it.
  if (back || !title.empty()) {
    column.emplace<ScreenHeader>(std::move(title), std::move(back));
  }
  top_ = &column.emplace<Linear>(Axis::Vertical);
  ScrollView& scroll = column.emplace<ScrollView>();
  scroll.setFlex(1);
  rows_ = &scroll.setContent(std::make_unique<Linear>(Axis::Vertical, 0.0F, Insets{8, 0, 8, 24}));
}

}  // namespace veyrune::toolkit
