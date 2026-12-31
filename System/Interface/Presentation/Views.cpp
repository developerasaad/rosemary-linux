// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/Views.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Dialog.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkCanvas.h"

namespace veyrune::screens {
namespace {

constexpr float kStatusBar = 44;
constexpr float kMargin = 8;

}  // namespace

ScreenRoot::ScreenRoot() { stack_ = &emplace<ui::ScreenStack>(); }

void ScreenRoot::setWallpaper(int wallpaper) {
  if (wallpaper != wallpaper_) {
    wallpaper_ = wallpaper;
    invalidate();
  }
}

void ScreenRoot::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  ui::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
}

bool ScreenRoot::handleKey(const ui::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape && escape_) {
    escape_();
    return true;
  }
  return false;
}

OverlayRoot::OverlayRoot() {
  lock_ = &emplace<ui::Transient>(SkPoint{0, -48});
  quickSettings_ = &emplace<ui::Transient>(SkPoint{0, -64});
  volume_ = &emplace<ui::Transient>(SkPoint{48, 0});
  banner_ = &emplace<ui::Transient>(SkPoint{0, -48});
  power_ = &emplace<ui::Transient>(SkPoint{0, 32});
  dialogs_ = &emplace<ui::Dialogs>();
  message_ =
      &emplace<ui::Panel>(ui::ColorRole::SurfaceRaised, 20.0F, ui::Insets::symmetric(16, 10));
  messageText_ = &message_->emplace<ui::Label>("", ui::TextRole::Label);
  messageText_->setMaxLines(3);
  messageText_->setAlignment(ui::TextAlignment::Center);
  message_->setVisible(false);
}

void OverlayRoot::setMessage(const std::string& message) {
  messageText_->setText(message);
  message_->setVisible(!message.empty());
  requestLayout();
}

bool OverlayRoot::anything() const {
  return lock_->visible() || quickSettings_->visible() || volume_->visible() ||
         banner_->visible() || power_->visible() || dialogs_->visible() || message_->visible();
}

bool OverlayRoot::modal() const {
  return lock_->shown() || quickSettings_->shown() || power_->shown() || dialogs_->shown();
}

void OverlayRoot::setBannerHeight(float height) {
  bannerHeight_ = height;
  requestLayout();
}

SkRect OverlayRoot::volumeArea() const {
  const float width = std::min(size().width() - 2 * kMargin, 260.0F);
  return SkRect::MakeXYWH(size().width() - width - kMargin, kStatusBar + kMargin, width, 104);
}

SkRect OverlayRoot::bannerArea() const {
  return SkRect::MakeXYWH(0, kStatusBar, size().width(), bannerHeight_);
}

bool OverlayRoot::accepts(SkPoint point) const {
  return modal() || (volume_->shown() && volumeArea().contains(point.x(), point.y())) ||
         (banner_->shown() && bannerArea().contains(point.x(), point.y()));
}

bool OverlayRoot::handleKey(const ui::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape && escape_) {
    escape_();
    return true;
  }
  return false;
}

void OverlayRoot::layoutChildren(const ui::Appearance& appearance) {
  const SkRect all = localBounds();
  lock_->arrange(all, appearance);
  quickSettings_->arrange(all, appearance);
  volume_->arrange(volumeArea(), appearance);
  banner_->arrange(bannerArea(), appearance);
  power_->arrange(all, appearance);
  dialogs_->arrange(all, appearance);
  const float width = std::max(size().width() - 48, 0.0F);
  const SkSize message = message_->measure({width, 120}, appearance);
  message_->arrange(
      SkRect::MakeXYWH(24, size().height() - message.height() - 24, width, message.height()),
      appearance);
}

KeyboardPanel::KeyboardPanel(std::function<void(const ui::KeyEvent&)> typed,
                             std::function<void()> hide)
    : ui::Panel(ui::ColorRole::Surface) {
  auto& column = emplace<ui::Linear>(ui::Axis::Vertical);
  auto& bar = column.emplace<ui::Linear>(ui::Axis::Horizontal);
  auto& space = bar.emplace<ui::View>();
  space.setFlex(1);
  bar.emplace<ui::GlyphButton>(ui::Glyph::Close, "Hide keyboard").setOnClick(std::move(hide));
  auto& keys = column.emplace<ui::Keyboard>(std::move(typed));
  keys.setFlex(1);
}

}  // namespace veyrune::screens
