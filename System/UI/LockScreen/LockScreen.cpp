// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "UI/LockScreen/LockScreen.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "Interface/Components/Glyphs.h"
#include "Interface/Layout/Layouts.h"
#include "Interface/Theme/Wallpaper.h"
#include "include/core/SkCanvas.h"

namespace veyrune::screens {
namespace {

constexpr float kMargin = 24;

std::unique_ptr<ui::Label> centred(ui::TextRole role, ui::ColorRole color) {
  auto label = std::make_unique<ui::Label>("", role, color);
  label->setAlignment(ui::TextAlignment::Center);
  return label;
}

}  // namespace

LockScreen::LockScreen() {
  clock_ = &add(centred(ui::TextRole::Display, ui::ColorRole::TextPrimary));
  date_ = &add(centred(ui::TextRole::Headline, ui::ColorRole::TextSecondary));
  lines_ = &emplace<ui::Linear>(ui::Axis::Vertical, 8.0F);
  hint_ = &add(centred(ui::TextRole::Label, ui::ColorRole::TextSecondary));
  hint_->setText("Tap to unlock");
  entry_ = &emplace<ui::Panel>(ui::ColorRole::Surface, 28.0F, ui::Insets::all(20));
  auto& column = entry_->emplace<ui::Linear>(ui::Axis::Vertical, 10.0F);
  name_ = &column.add(centred(ui::TextRole::Headline, ui::ColorRole::TextPrimary));
  user_ = &column.emplace<ui::TextField>("User name");
  user_->setOnSubmit([this] { password_->focus(); });
  password_ = &column.emplace<ui::TextField>("Password", ui::TextFieldKind::Password);
  password_->setOnSubmit([this] { submit(); });
  message_ = &column.add(centred(ui::TextRole::Label, ui::ColorRole::Accent));
  message_->setPreferredSize({0, 22});
  message_->setMaxLines(1);
  auto& buttons = column.emplace<ui::Linear>(ui::Axis::Horizontal, 12.0F);
  ui::Button& back = buttons.emplace<ui::Button>("Cancel", ui::ButtonStyle::Tonal);
  back.setFlex(1);
  back.setOnClick([this] { conceal(); });
  ui::Button& unlock = buttons.emplace<ui::Button>("Unlock", ui::ButtonStyle::Filled);
  unlock.setFlex(1);
  unlock.setOnClick([this] { submit(); });
  entry_->setVisible(false);
}

void LockScreen::setStatus(std::unique_ptr<ui::View> status) { status_ = &add(std::move(status)); }

void LockScreen::setWallpaper(int wallpaper) {
  if (wallpaper != wallpaper_) {
    wallpaper_ = wallpaper;
    invalidate();
  }
}

void LockScreen::setTime(std::string clock, std::string date) {
  clock_->setText(std::move(clock));
  date_->setText(std::move(date));
}

void LockScreen::setNotifications(std::vector<std::string> lines) {
  lines_->clearChildren();
  for (std::string& line : lines) {
    auto& card =
        lines_->emplace<ui::Panel>(ui::ColorRole::Surface, 16.0F, ui::Insets::symmetric(16, 10));
    card.emplace<ui::Label>(std::move(line), ui::TextRole::Label);
  }
  requestLayout();
}

void LockScreen::setUser(std::string name, bool editable) {
  userName_ = std::move(name);
  editable_ = editable;
  name_->setText(userName_);
  name_->setVisible(!editable);
  user_->setVisible(editable);
  user_->setText(userName_);
}

std::string LockScreen::userName() const { return editable_ ? user_->text() : userName_; }

void LockScreen::reveal() {
  if (entry_->visible()) {
    return;
  }
  entry_->setVisible(true);
  hint_->setVisible(false);
  lines_->setVisible(false);
  showMessage({});
  requestLayout();
  password_->focus();
  if (revealedChanged_) {
    revealedChanged_();
  }
}

void LockScreen::conceal() {
  password_->clear();
  if (!entry_->visible()) {
    return;
  }
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  entry_->setVisible(false);
  hint_->setVisible(true);
  lines_->setVisible(true);
  requestLayout();
  if (revealedChanged_) {
    revealedChanged_();
  }
}

bool LockScreen::revealed() const { return entry_->visible(); }

void LockScreen::setBusy(bool busy) {
  busy_ = busy;
  if (busy) {
    showMessage("Checking\u2026");
  }
}

void LockScreen::showMessage(std::string message) { message_->setText(std::move(message)); }

void LockScreen::submit() {
  if (busy_ || password_->text().empty() || !submitted_) {
    return;
  }
  auth::Secret secret;
  // A field holds no more than a Secret does.
  if (!secret.append(password_->text())) {
    return;
  }
  password_->clear();
  submitted_(std::move(secret));
}

void LockScreen::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  ui::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
  if (!entry_->visible()) {
    ui::drawGlyph(canvas, ui::Glyph::Lock,
                  SkRect::MakeXYWH(size().width() / 2 - 12, size().height() - 96, 24, 24),
                  appearance.color(ui::ColorRole::TextSecondary));
  }
}

ui::EventResult LockScreen::handle(const ui::TouchEvent& event) {
  if (tap_.handle(event) && !revealed()) {
    reveal();
  }
  return ui::EventResult::Handled;
}

bool LockScreen::handleKey(const ui::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape) {
    conceal();
    return true;
  }
  // Typing on a hardware keyboard opens the entry.
  if (event.pressed && !revealed() && (!event.text.empty() || event.keysym == XKB_KEY_Return)) {
    reveal();
    return true;
  }
  return false;
}

void LockScreen::layoutChildren(const ui::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height();
  if (status_) {
    status_->arrange(SkRect::MakeWH(width, 44), appearance);
  }
  // Higher up while the keyboard takes the lower part.
  const bool compact = entry_->visible();
  const float top = compact ? 52 : std::max(height * 0.12F, 64.0F);
  clock_->measure({width, 90}, appearance);
  clock_->arrange(SkRect::MakeXYWH(0, top, width, 80), appearance);
  date_->measure({width, 30}, appearance);
  date_->arrange(SkRect::MakeXYWH(0, top + 80, width, 28), appearance);
  const SkSize lines = lines_->measure({width - 2 * kMargin, height * 0.4F}, appearance);
  lines_->arrange(SkRect::MakeXYWH(kMargin, top + 132, width - 2 * kMargin, lines.height()),
                  appearance);
  hint_->measure({width, 30}, appearance);
  hint_->arrange(SkRect::MakeXYWH(0, height - 64, width, 24), appearance);
  const float entryWidth = std::min(width - 2 * kMargin, 400.0F);
  const SkSize entry = entry_->measure({entryWidth, height}, appearance);
  const float entryTop = std::max(top + 116, height - entry.height() - 16);
  entry_->arrange(
      SkRect::MakeXYWH((width - entryWidth) / 2, std::min(entryTop, height - entry.height()),
                       entryWidth, entry.height()),
      appearance);
}

}  // namespace veyrune::screens
