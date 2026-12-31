// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Screens/LockScreen/LockScreen.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "Interface/Components/Panel.h"
#include "Interface/Components/StatusBar.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/effects/SkGradient.h"

namespace veyrune::interface {
namespace {

constexpr float kMargin = 24;
// Between the keyboard and the bottom edge.
constexpr float kKeyboardGap = 12;
// The account and its field are centred this far down the space between the
// status bar and the keyboard: balanced, and near the thumbs that type.
constexpr float kEntryPlace = 0.6F;
constexpr float kFieldHeight = 52;
// A release faster than this decides the direction, in logical pixels a second.
constexpr float kFling = 600;
// Otherwise the shutter must have moved this far from where it was.
constexpr float kCommit = 0.25F;
// The shade that the shutter's lower edge casts on what it uncovers.
constexpr float kShadow = 24;
// How much the password screen dims the wallpaper.
constexpr float kDim = 0.75F;
constexpr const char* kPrompt = "Enter password";

// The password screen; the lock screen places its children.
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

// The lock screen itself, opaque, which moves up out of the way.
class LockScreen::Shutter final : public toolkit::View {
 public:
  void setWallpaper(int wallpaper) {
    wallpaper_ = wallpaper;
    invalidate();
  }

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override {
    toolkit::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
    if (offset().y() >= 0) {
      return;
    }
    const std::array<SkPoint, 2> ends = {SkPoint{0, size().height()},
                                         SkPoint{0, size().height() + kShadow}};
    const std::array<SkColor4f, 2> colors = {SkColor4f{0, 0, 0, 0.3F}, SkColor4f{0, 0, 0, 0}};
    SkPaint shade;
    shade.setShader(SkShaders::LinearGradient(
        ends.data(), SkGradient(SkGradient::Colors(colors, SkTileMode::kClamp), {})));
    canvas.drawRect(SkRect::MakeXYWH(0, size().height(), size().width(), kShadow), shade);
  }

  // Touches on it do not reach the password screen that it still covers.
  toolkit::EventResult handle(const toolkit::TouchEvent&) override {
    return toolkit::EventResult::Handled;
  }

 protected:
  void layoutChildren(const toolkit::Appearance&) override {}

 private:
  int wallpaper_ = 0;
};

LockScreen::LockScreen() {
  entry_ = &emplace<Group>();
  name_ = &entry_->add(centred(toolkit::TextRole::Title, toolkit::ColorRole::TextPrimary));
  password_ = &entry_->emplace<toolkit::TextField>(kPrompt, toolkit::TextFieldKind::Password);
  // The keyboard below is its own.
  password_->setSystemKeyboard(false);
  password_->setOnSubmit([this] { submit(); });
  keyboard_ =
      &entry_->emplace<toolkit::Keyboard>([this](const toolkit::KeyEvent& event) { type(event); });
  keyboard_->setPurpose(toolkit::KeyboardPurpose::Password);

  shutter_ = &emplace<Shutter>();
  clock_ = &shutter_->add(centred(toolkit::TextRole::Display, toolkit::ColorRole::TextPrimary));
  date_ = &shutter_->add(centred(toolkit::TextRole::Headline, toolkit::ColorRole::TextSecondary));
  lines_ = &shutter_->emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  lockMark_ = &shutter_->emplace<LockMark>();
  hint_ = &shutter_->add(centred(toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary));
  hint_->setText("Swipe up to unlock");
  entry_->setEnabled(false);
  apply();
}

void LockScreen::type(const toolkit::KeyEvent& event) {
  if (open_) {
    password_->handleKey(event);
  }
}

void LockScreen::setStatus(std::unique_ptr<toolkit::View> status) {
  status_ = &add(std::move(status));
}

void LockScreen::setWallpaper(int wallpaper) {
  if (wallpaper != wallpaper_) {
    wallpaper_ = wallpaper;
    shutter_->setWallpaper(wallpaper);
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

void LockScreen::setUser(const std::string& name) {
  userName_ = name;
  name_->setText(userName_);
}

void LockScreen::reveal() {
  if (!open_) {
    setOpen(true, true);
  }
}

void LockScreen::dismiss() {
  if (open_) {
    drag_.reset();
    dragging_ = false;
    setOpen(false, true);
  }
}

void LockScreen::conceal() {
  // A finger still down moves nothing any more.
  drag_.reset();
  dragging_ = false;
  setOpen(false, false);
}

void LockScreen::setOpen(bool open, bool animated, float velocity) {
  const bool changed = open != open_;
  open_ = open;
  entry_->setEnabled(open);
  if (open) {
    // Typing goes to the password at once.
    password_->focus();
  } else {
    password_->clear();
    showMessage({});
    if (auto* target = host(); target && target->focused() == password_) {
      target->focus(nullptr);
    }
  }
  const float end = open ? 1 : 0;
  if (animated) {
    // Critically damped: the shutter stops where it goes.
    progress_.release(end, velocity, toolkit::Curve::spring(0.35F, 1.0F));
  } else {
    progress_.set(end);
  }
  apply();
  if (progress_.running()) {
    animate();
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
  return running;
}

void LockScreen::apply() {
  const float p = std::clamp(progress_.value(), 0.0F, 1.0F);
  shutter_->setOffset({0, -p * size().height()});
  shutter_->setVisible(p < 1);
  entry_->setVisible(p > 0);
  invalidate();
}

void LockScreen::setBusy(bool busy) {
  busy_ = busy;
  checked_ = checked_ || busy;
  password_->setPlaceholder(busy ? "Checking\u2026" : kPrompt);
  // What is typed meanwhile, on any keyboard, would be lost with the answer.
  password_->setReadOnly(busy);
  if (busy) {
    password_->setError({});
  }
}

void LockScreen::showMessage(const std::string& message) {
  if (!message.empty()) {
    password_->clear();
  }
  password_->setError(message);
  if (std::exchange(checked_, false) && !message.empty()) {
    password_->shake();
  }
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
  // Under a closed shutter nothing of it shows.
  if (progress_.value() <= 0) {
    return;
  }
  toolkit::paintWallpaper(canvas, localBounds(), wallpaper_, appearance.dark);
  SkPaint dim;
  dim.setColor(appearance.color(toolkit::ColorRole::Background));
  dim.setAlphaf(kDim);
  canvas.drawRect(localBounds(), dim);
}

float LockScreen::travel() const { return std::max(size().height(), 1.0F); }

void LockScreen::press(const toolkit::TouchEvent& event) {
  drag_.reset();
  drag_.handle(event);
  dragging_ = false;
  // A finger catches a moving shutter where it is.
  dragStart_ = std::clamp(progress_.value(), 0.0F, 1.0F);
  progress_.set(dragStart_);
  apply();
}

// The shutter follows the finger, up or down.
void LockScreen::follow() {
  dragging_ = true;
  progress_.set(std::clamp(dragStart_ - drag_.translation() / travel(), 0.0F, 1.0F));
  apply();
}

void LockScreen::release(const toolkit::TouchEvent& event, toolkit::DragRecognizer::State state) {
  const float velocity = state == toolkit::DragRecognizer::State::Finished ? drag_.velocity() : 0;
  drag_.reset();
  if (std::exchange(dragging_, false) && event.phase == toolkit::TouchPhase::Up) {
    const bool open = velocity < -kFling  ? true
                      : velocity > kFling ? false
                                          : progress_.value() > (open_ ? 1 - kCommit : kCommit);
    setOpen(open, true, -velocity / travel());
  } else if (progress_.value() != (open_ ? 1.0F : 0.0F)) {
    // It goes on to where it was heading.
    setOpen(open_, true);
  }
}

bool LockScreen::intercept(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    // Another finger does not take over a moving shutter. Fast typing on the
    // uncovered keyboard must not move it, and the status bar's pull is its own.
    const float y = event.position.y();
    const bool typing =
        open_ && y >= keyboard_->bounds().top() && y >= size().height() + shutter_->offset().y();
    if (!dragging_) {
      if (typing || y < StatusBar::kHeight) {
        drag_.reset();
      } else {
        press(event);
      }
    }
    return false;
  }
  if (!drag_.follows(event.id)) {
    return false;
  }
  const toolkit::DragRecognizer::State state = drag_.handle(event);
  if (event.phase == toolkit::TouchPhase::Motion) {
    if (state != toolkit::DragRecognizer::State::Dragging) {
      return false;
    }
    follow();
    return true;
  }
  release(event, state);
  return false;
}

toolkit::EventResult LockScreen::handle(const toolkit::TouchEvent& event) {
  if (event.phase == toolkit::TouchPhase::Down) {
    if (!dragging_) {
      press(event);
    }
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
  release(event, state);
  return toolkit::EventResult::Handled;
}

bool LockScreen::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && event.keysym == XKB_KEY_Escape) {
    dismiss();
    return true;
  }
  // Typing on a hardware keyboard opens the password screen, and counts.
  if (event.pressed && !open_ && (!event.text.empty() || event.keysym == XKB_KEY_Return)) {
    reveal();
    if (!event.text.empty()) {
      type(event);
    }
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
    place(*status_, SkRect::MakeWH(width, StatusBar::kHeight));
  }
  entry_->arrange(localBounds(), appearance);
  shutter_->arrange(localBounds(), appearance);

  const float top = std::max(height * 0.12F, 64.0F);
  place(*clock_, SkRect::MakeXYWH(0, top, width, 80));
  place(*date_, SkRect::MakeXYWH(0, top + 80, width, 28));
  const SkSize lines = lines_->measure({width - 2 * kMargin, height * 0.4F}, appearance);
  lines_->arrange(SkRect::MakeXYWH(kMargin, top + 132, width - 2 * kMargin, lines.height()),
                  appearance);
  place(*lockMark_, SkRect::MakeXYWH(width / 2 - 12, height - 96, 24, 24));
  place(*hint_, SkRect::MakeXYWH(0, height - 64, width, 24));

  // The keyboard is at the bottom; above it the account over the field.
  const SkSize keys = keyboard_->measure({width, height / 2}, appearance);
  const float keyboardTop = height - keys.height() - kKeyboardGap;
  keyboard_->arrange(SkRect::MakeXYWH(0, keyboardTop, width, keys.height()), appearance);
  const float column = std::min(width - 2 * kMargin, 400.0F);
  const float left = std::round((width - column) / 2);
  const float field =
      std::round(StatusBar::kHeight + kEntryPlace * (keyboardTop - StatusBar::kHeight));
  place(*name_, SkRect::MakeXYWH(left, field - 52, column, 36));
  place(*password_, SkRect::MakeXYWH(left, field, column, kFieldHeight));
  apply();
}

}  // namespace veyrune::interface
