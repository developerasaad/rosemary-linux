// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/ApplicationHeader.h"

#include <algorithm>
#include <utility>

#include "Interface/Components/Button.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::screens {
namespace {

constexpr float kMargin = 16;
// The space between the title and the controls, and the controls' inset from the edge.
constexpr float kInset = 4;

}  // namespace

ApplicationHeader::ApplicationHeader() {
  close_ = &emplace<ui::GlyphButton>(ui::Glyph::Close, "Close");
  keyboard_ = &emplace<ui::GlyphButton>(ui::Glyph::Keyboard, "Keyboard");
  keyboard_->setVisible(false);
}

void ApplicationHeader::setTitle(std::string title) {
  if (title != title_) {
    title_ = std::move(title);
    invalidate();
  }
}

void ApplicationHeader::setKeyboardControl(bool shown) {
  if (keyboard_->visible() != shown) {
    keyboard_->setVisible(shown);
    requestLayout();
    invalidate();
  }
}

void ApplicationHeader::setOnClose(std::function<void()> callback) {
  close_->setOnClick(std::move(callback));
}

void ApplicationHeader::setOnKeyboard(std::function<void()> callback) {
  keyboard_->setOnClick(std::move(callback));
}

void ApplicationHeader::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  SkPaint background;
  background.setColor(appearance.color(ui::ColorRole::Background));
  canvas.drawRect(localBounds(), background);

  const float height = size().height();
  const float controls = (keyboard_->visible() ? 2 : 1) * ui::GlyphButton::kSide + kInset;
  const float left = kMargin;
  const float right = std::max(left, size().width() - controls - kMargin / 2);
  titleBlock_.set(title_,
                  ui::textStyle(appearance, ui::TextRole::Headline, ui::ColorRole::TextPrimary));
  titleBlock_.paint(canvas, SkRect::MakeLTRB(left, 0, right, height));
}

void ApplicationHeader::layoutChildren(const ui::Appearance& appearance) {
  const float top = (size().height() - ui::GlyphButton::kSide) / 2;
  const float side = ui::GlyphButton::kSide;
  close_->arrange(SkRect::MakeXYWH(size().width() - side - kInset, top, side, side), appearance);
  keyboard_->arrange(SkRect::MakeXYWH(size().width() - 2 * side - kInset, top, side, side),
                     appearance);
}

}  // namespace veyrune::screens
