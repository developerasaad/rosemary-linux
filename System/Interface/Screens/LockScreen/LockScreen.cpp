// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Screens/LockScreen/LockScreen.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::interface {
namespace {

constexpr float kMargin = 24;
// Between the keyboard and the bottom edge.
constexpr float kKeyboardGap = 12;
// How far the screens move as one gives way to the other.
constexpr float kRise = 64;
// A release faster than this decides the direction, in logical pixels a second.
constexpr float kFling = 600;
// Where the password screen begins to show, and where it is complete.
constexpr float kFadeStart = 0.2F;
constexpr float kFadeEnd = 0.8F;
constexpr const char* kPrompt = "Enter password";

// Holds one of the two screens; the lock screen places its children.
class Group final : public toolkit::View {
 protected:
  void layoutChildren(const toolkit::Appearance&) override {}
};

class LockMark final : public toolkit::View {
 public:
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override {
    toolkit::drawGlyph(canvas, toolkit::Glyph::Lock, localBounds(),
                       appearance.color(toolkit::ColorRole::TextSecondary));
  }
};

std::unique_ptr<toolkit::Label> centred(toolkit::TextRole role, toolkit::ColorRole color) {
  auto label = std::make_unique<toolkit::Label>("", role, color);
  label->setAlignment(toolkit::TextAlignment::Center);
  return label;
}

}  // namespace

LockScreen::LockScreen() {
  face_ = &emplace<Group>();
  clock_ = &face_->add(centred(toolkit::TextRole::Display, toolkit::ColorRole::TextPrimary));
  date_ = &face_->add(centred(toolkit::TextRole::Headline, toolkit::ColorRole::TextSecondary));
  lines_ = &face_->emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  lockMark_ = &face_->emplace<LockMark>();
  hint_ = &face_->add(centred(toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary));
  hint_->setText("Swipe up to unlock");

  entry_ = &emplace<Group>();
  auto& back = entry_->emplace<toolkit::GlyphButton>(toolkit::Glyph::Back, "Back");
  back.setOnClick([this] { setOpen(false, true); });
  back_ = &back;
  name_ = &entry_->add(centred(toolkit::TextRole::Title, toolkit::ColorRole::TextPrimary));
  user_ = &entry_->emplace<toolkit::TextField>("User name");
  user_->setOnSubmit([this] { password_->focus(); });
  user_->setVisible(false);
  password_ = &entry_->emplace<toolkit::TextField>("Password", toolkit::TextFieldKind::Password);
  password_->setOnSubmit([this] { submit(); });
  message_ = &entry_->add(centred(toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary));
  message_->setMaxLines(2);
  message_->setText(kPrompt);
  unlock_ = &entry_->emplace<toolkit::Button>("Unlock", toolkit::ButtonStyle::Filled);
  unlock_->setOnClick([this] { submit(); });
  keyboard_ =
      &entry_->emplace<toolkit::Keyboard>([this](const toolkit::KeyEvent& event) { type(event); });
  apply();
}

void LockScreen::type(const toolkit::KeyEvent& event) {
  if (!open_) {
    return;
  }
  const toolkit::ViewHost* target = host();
  toolkit::TextField* field = editable_ && target && target->focused() == user_ ? user_ : password_;
  field->handleKey(event);
}

void LockScreen::setStatus(std::unique_ptr<toolkit::View> status) {
  status_ = &add(std::move(status));
}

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
    auto& card = lines_->emplace<toolkit::Panel>(toolkit::ColorRole::Surface, 16.0F,
                                                 toolkit::Insets::symmetric(16, 10));
    card.emplace<toolkit::Label>(std::move(line), toolkit::TextRole::Label);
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
  if (!open_) {
    setOpen(true, true);
  }
}

void LockScreen::conceal() { setOpen(false, false); }

void LockScreen::setOpen(bool open, bool animated, float velocity) {
  const bool changed = open != open_;
  open_ = open;
  if (!open) {
    password_->clear();
    showMessage({});
    if (auto* target = host();
        target && (target->focused() == password_ || target->focused() == user_)) {
      target->focus(nullptr);
    }
  }
  face_->setEnabled(!open);
  entry_->setEnabled(open);
  const float end = open ? 1 : 0;
  if (animated) {
    progress_.release(end, velocity, appearance().motion.standard);
  } else {
    progress_.set(end);
  }
  apply();
  if (progress_.running()) {
    animate();
  } else {
    settled();
  }
  if (changed && revealedChanged_) {
    revealedChanged_();
  }
}

bool LockScreen::onFrame(toolkit::Time now) {
  if (!progress_.running()) {
    return false;
  }
  const bool running = progress_.advance(now);
  apply();
  if (!running) {
    settled();
  }
  return running;
}

void LockScreen::apply() {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  // The two opacities add up to one, so the screen is never empty on the way.
  const float entry = std::clamp((p - kFadeStart) / (kFadeEnd - kFadeStart), 0.0F, 1.0F);
  face_->setVisible(entry < 1);
  face_->setOpacity(1 - entry);
  face_->setOffset({0, -kRise * p});
  entry_->setVisible(entry > 0);
  entry_->setOpacity(entry);
  entry_->setOffset({0, kRise * (1 - p)});
  // The scrim of the password screen follows the progress.
  invalidate();
}

// Typing goes to the password once the password screen is in place.
void LockScreen::settled() {
  if (open_) {
    (editable_ && user_->text().empty() ? user_ : password_)->focus();
  }
}

void LockScreen::setBusy(bool busy) {
  busy_ = busy;
  if (busy) {
    showMessage("Checking\u2026");
  }
}

void LockScreen::showMessage(const std::string& message) {
  message_->setText(message.empty() ? kPrompt : message);
}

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

void LockScreen::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  toolkit::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  if (p > 0) {
    SkPaint scrim;
    scrim.setColor(appearance.color(toolkit::ColorRole::Background));
    scrim.setAlphaf(0.75F * p);
    canvas.drawRect(localBounds(), scrim);
  }
}

float LockScreen::travel() const { return std::max(size().height() * 0.35F, 1.0F); }

void LockScreen::press(const toolkit::TouchEvent& event) {
  drag_.reset();
  drag_.handle(event);
  dragStart_ = progress_.value();
  dragging_ = false;
}

// The screens follow the finger: up towards the password, down away from it.
void LockScreen::follow() {
  dragging_ = true;
  progress_.set(std::clamp(dragStart_ - drag_.translation() / travel(), 0.0F, 1.0F));
  apply();
}

bool LockScreen::intercept(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    press(event);
    // Fast typing must not drag the screen away.
    if (open_ && event.position.y() >= keyboard_->bounds().top()) {
      drag_.reset();
    }
    return false;
  }
  if (!drag_.follows(event.id)) {
    return false;
  }
  if (drag_.handle(event) == toolkit::DragRecognizer::State::Dragging &&
      event.phase == toolkit::TouchPhase::Motion) {
    follow();
    return true;
  }
  return false;
}

toolkit::EventResult LockScreen::handle(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    press(event);
    return toolkit::EventResult::Handled;
  }
  if (!drag_.follows(event.id)) {
    return toolkit::EventResult::Handled;
  }
  const toolkit::DragRecognizer::State state = drag_.handle(event);
  if (event.phase == toolkit::TouchPhase::Motion) {
    if (state != toolkit::DragRecognizer::State::Dragging) {
      return toolkit::EventResult::Handled;
    }
    follow();
    return toolkit::EventResult::Captured;
  }
  const float velocity = state == toolkit::DragRecognizer::State::Finished ? drag_.velocity() : 0;
  drag_.reset();
  if (std::exchange(dragging_, false)) {
    const bool open = velocity < -kFling  ? true
                      : velocity > kFling ? false
                                          : progress_.value() > (open_ ? 0.6F : 0.4F);
    setOpen(open, true, -velocity / travel());
  }
  return toolkit::EventResult::Handled;
}

bool LockScreen::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape) {
    setOpen(false, true);
    return true;
  }
  // Typing on a hardware keyboard opens the password screen.
  if (event.pressed && !open_ && (!event.text.empty() || event.keysym == XKB_KEY_Return)) {
    reveal();
    return true;
  }
  return false;
}

void LockScreen::layoutChildren(const toolkit::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height();
  const auto place = [&appearance](toolkit::View& view, const SkRect& bounds) {
    view.measure({bounds.width(), bounds.height()}, appearance);
    view.arrange(bounds, appearance);
  };
  if (status_) {
    place(*status_, SkRect::MakeWH(width, 44));
  }
  face_->arrange(localBounds(), appearance);
  entry_->arrange(localBounds(), appearance);

  const float top = std::max(height * 0.12F, 64.0F);
  place(*clock_, SkRect::MakeXYWH(0, top, width, 80));
  place(*date_, SkRect::MakeXYWH(0, top + 80, width, 28));
  const SkSize lines = lines_->measure({width - 2 * kMargin, height * 0.4F}, appearance);
  lines_->arrange(SkRect::MakeXYWH(kMargin, top + 132, width - 2 * kMargin, lines.height()),
                  appearance);
  place(*lockMark_, SkRect::MakeXYWH(width / 2 - 12, height - 96, 24, 24));
  place(*hint_, SkRect::MakeXYWH(0, height - 64, width, 24));

  const float column = std::min(width - 2 * kMargin, 400.0F);
  const float left = (width - column) / 2;
  // The keyboard is at the bottom, the fields above it.
  const SkSize keys = keyboard_->measure({width, height / 2}, appearance);
  keyboard_->arrange(
      SkRect::MakeXYWH(0, height - keys.height() - kKeyboardGap, width, keys.height()), appearance);
  const float first = std::max(height * 0.13F, 100.0F);
  place(*back_, SkRect::MakeXYWH(8, 52, 44, 44));
  place(*name_, SkRect::MakeXYWH(left, first, column, 36));
  place(*user_, SkRect::MakeXYWH(left, first - 16, column, 52));
  place(*password_, SkRect::MakeXYWH(left, first + 52, column, 52));
  place(*message_, SkRect::MakeXYWH(left, first + 112, column, 40));
  place(*unlock_, SkRect::MakeXYWH(left, first + 160, column, 52));
}

}  // namespace veyrune::interface
