// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Widgets.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::ui {
namespace {

float widthOf(const Constraints& constraints) {
  return std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 320;
}

}  // namespace

void GlyphButton::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (pressDepth() > 0) {
    fillRect(canvas, localBounds(), size().height() / 2,
             withAlpha(appearance.color(ColorRole::TextPrimary), 0.12F * pressDepth()));
  }
  drawGlyph(canvas, glyph_, localBounds().makeInset(11, 11),
            appearance.color(ColorRole::TextPrimary));
}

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

void Skeleton::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const float row = appearance.metrics.rowHeight;
  const SkColor color = appearance.color(ColorRole::SurfaceRaised);
  for (int i = 0; i < rows_; ++i) {
    const float top = static_cast<float>(i) * row;
    fillRect(canvas, SkRect::MakeXYWH(16, top + row / 2 - 12, 24, 24), 12, color);
    fillRect(canvas, SkRect::MakeXYWH(56, top + row / 2 - 14, size().width() * 0.45F, 12), 6,
             color);
    fillRect(canvas, SkRect::MakeXYWH(56, top + row / 2 + 6, size().width() * 0.28F, 8), 4, color);
  }
}

SkSize Skeleton::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  return {widthOf(constraints), static_cast<float>(rows_) * appearance.metrics.rowHeight};
}

void ProgressBar::paint(SkCanvas& canvas, const Appearance& appearance) const {
  if (!active_) {
    return;
  }
  const float width = size().width();
  const float part = width * 0.3F;
  const float left = phase_ * (width + part) - part;
  canvas.save();
  canvas.clipRect(localBounds());
  fillRect(canvas, SkRect::MakeXYWH(left, 0, part, size().height()), size().height() / 2,
           appearance.color(ColorRole::Accent));
  canvas.restore();
}

bool ProgressBar::onFrame(Time now) {
  if (!active_) {
    return false;
  }
  if (last_ != Time{}) {
    const std::chrono::duration<float> elapsed = now - last_;
    phase_ = std::fmod(phase_ + elapsed.count() / 1.4F, 1.0F);
  }
  last_ = now;
  invalidate();
  return true;
}

void ProgressBar::setActive(bool active) {
  if (active == active_) {
    return;
  }
  active_ = active;
  last_ = Time{};
  invalidate();
  if (active) {
    animate();
  }
}

SkSize ProgressBar::onMeasure(const Constraints& constraints, const Appearance&) {
  return {widthOf(constraints), 3};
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

}  // namespace veyrune::ui
