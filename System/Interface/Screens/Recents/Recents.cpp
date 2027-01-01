// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Screens/Recents/Recents.h"

#include <algorithm>
#include <utility>

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::interface {

namespace {

// The height of the row of the button, and the space above the cards for their
// icons.
constexpr float kActions = 72;
constexpr float kIcons = 56;
constexpr float kActionRise = 24;

}  // namespace

Recents::Recents(float bottomInset, std::function<void()> clearAll) : bottomInset_(bottomInset) {
  empty_ = &emplace<toolkit::Label>("No recent items", toolkit::TextRole::Headline,
                                    toolkit::ColorRole::TextSecondary);
  empty_->setAlignment(toolkit::TextAlignment::Center);
  clear_ = &emplace<toolkit::Button>("Clear all", toolkit::ButtonStyle::Tonal);
  clear_->setOnClick(std::move(clearAll));
}

void Recents::setProgress(float shown) {
  setOpacity(shown);
  // The action rises into its place.
  clear_->setOffset({0, (1 - shown) * kActionRise});
}
void Recents::setEmpty(bool empty) {
  empty_->setVisible(empty);
  clear_->setVisible(!empty);
}

SkIRect Recents::cardArea(SkISize screen, float topInset, float bottomInset) {
  const int top = static_cast<int>(topInset + kIcons);
  const int bottom = static_cast<int>(static_cast<float>(screen.height()) - bottomInset - kActions);
  return SkIRect::MakeLTRB(0, top, screen.width(), std::max(bottom, top));
}

void Recents::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  SkPaint scrim;
  scrim.setColor(appearance.color(toolkit::ColorRole::Scrim));
  canvas.drawRect(localBounds(), scrim);
}

void Recents::layoutChildren(const toolkit::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height();
  empty_->measure({width, 40}, appearance);
  empty_->arrange(SkRect::MakeXYWH(0, height / 2 - 20, width, 40), appearance);
  const SkSize button = clear_->measure({width, kActions}, appearance);
  clear_->arrange(SkRect::MakeXYWH((width - button.width()) / 2,
                                   height - bottomInset_ - (kActions + button.height()) / 2,
                                   button.width(), button.height()),
                  appearance);
}

}  // namespace veyrune::interface
