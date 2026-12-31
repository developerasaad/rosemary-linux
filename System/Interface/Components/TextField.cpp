// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/TextField.h"

#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

constexpr float kPadding = 16;
constexpr float kCaretWidth = 2;
// How long a shake lasts, how far it goes and how often it crosses over.
constexpr float kShakeSeconds = 0.4F;
constexpr float kShakeDistance = 10;
constexpr float kShakes = 3;
constexpr const char* kBullet = "\u2022";

bool continuation(char byte) { return (static_cast<unsigned char>(byte) & 0xC0) == 0x80; }

std::string bullets(std::string_view text) {
  std::string result;
  for (const char byte : text) {
    if (!continuation(byte)) {
      result += kBullet;
    }
  }
  return result;
}

}  // namespace

TextField::TextField(std::string placeholder, TextFieldKind kind)
    : placeholder_(std::move(placeholder)), kind_(kind) {
  if (kind_ == TextFieldKind::Password) {
    // Never reallocated, so that no copy of the password is left behind.
    text_.reserve(kMaxBytes);
  }
}

TextField::~TextField() { wipe(); }

void TextField::wipe() {
  if (kind_ != TextFieldKind::Password) {
    return;
  }
  // Up to the capacity, where erased characters remain.
  text_.resize(text_.capacity());
  explicit_bzero(text_.data(), text_.size());
  text_.clear();
}

std::size_t TextField::previous(std::size_t position) const {
  while (position > 0 && continuation(text_[--position])) {
  }
  return position;
}

std::size_t TextField::next(std::size_t position) const {
  if (position < text_.size()) {
    ++position;
    while (position < text_.size() && continuation(text_[position])) {
      ++position;
    }
  }
  return position;
}

void TextField::setText(std::string text) {
  if (text.size() > kMaxBytes) {
    std::size_t end = kMaxBytes;
    while (end > 0 && continuation(text[end])) {
      --end;
    }
    text.resize(end);
  }
  if (kind_ == TextFieldKind::Password) {
    wipe();
    text_.append(text);
    explicit_bzero(text.data(), text.size());
  } else {
    text_ = std::move(text);
  }
  preedit_.clear();
  cursor_ = text_.size();
  moved();
}

void TextField::setPlaceholder(std::string placeholder) {
  if (placeholder != placeholder_) {
    placeholder_ = std::move(placeholder);
    invalidate();
  }
}

void TextField::setError(std::string error) {
  if (error != error_) {
    error_ = std::move(error);
    invalidate();
  }
}

void TextField::shake() {
  shake_.set(0);
  shake_.to(1, Curve::timed(kShakeSeconds));
  animate();
}

bool TextField::onFrame(Time now) {
  if (!shake_.running()) {
    return false;
  }
  const bool running = shake_.advance(now);
  const float p = std::clamp(shake_.value(), 0.0F, 1.0F);
  const float x =
      running ? std::sin(p * kShakes * 2 * std::numbers::pi_v<float>) * (1 - p) * kShakeDistance
              : 0.0F;
  setOffset({x, 0});
  return running;
}

void TextField::setSystemKeyboard(bool wanted) {
  systemKeyboard_ = wanted;
  moved();
}

void TextField::focus() {
  if (ViewHost* target = host()) {
    target->focus(this);
  }
}

void TextField::moved() {
  invalidate();
  if (ViewHost* target = host()) {
    target->textInputChanged(*this);
  }
}

void TextField::changed() {
  moved();
  if (const auto callback = changed_) {
    callback(text_);
  }
}

void TextField::insert(const std::string& text) {
  if (readOnly_ || text.empty() || text_.size() + text.size() > kMaxBytes) {
    return;
  }
  error_.clear();
  text_.insert(cursor_, text);
  cursor_ += text.size();
  changed();
}

void TextField::erase(std::size_t from, std::size_t to) {
  if (!readOnly_ && from < to) {
    text_.erase(from, to - from);
    cursor_ = from;
    changed();
  }
}

bool TextField::handleKey(const KeyEvent& event) {
  if (!event.pressed) {
    return false;
  }
  switch (event.keysym) {
    case XKB_KEY_BackSpace:
      erase(previous(cursor_), cursor_);
      return true;
    case XKB_KEY_Delete:
      erase(cursor_, next(cursor_));
      return true;
    case XKB_KEY_Left:
      cursor_ = previous(cursor_);
      moved();
      return true;
    case XKB_KEY_Right:
      cursor_ = next(cursor_);
      moved();
      return true;
    case XKB_KEY_Home:
      cursor_ = 0;
      moved();
      return true;
    case XKB_KEY_End:
      cursor_ = text_.size();
      moved();
      return true;
    case XKB_KEY_Return:
    case XKB_KEY_KP_Enter:
      // A held key submits once.
      if (!event.repeated) {
        if (const auto callback = submitted_) {
          callback();
        }
      }
      return true;
    default:
      // A combination is not text.
      if (event.control || event.alt || event.logo || event.text.empty()) {
        return false;
      }
      insert(event.text);
      return true;
  }
}

void TextField::handleTextInput(const TextInputEvent& event) {
  preedit_ = event.preedit;
  std::size_t from = cursor_ - std::min<std::size_t>(event.deleteBefore, cursor_);
  std::size_t to = std::min<std::size_t>(cursor_ + event.deleteAfter, text_.size());
  // Never split a character.
  while (from > 0 && continuation(text_[from])) {
    --from;
  }
  while (to < text_.size() && continuation(text_[to])) {
    ++to;
  }
  erase(from, to);
  insert(event.commit);
  invalidate();
}

std::string TextField::shown(std::size_t& caret) const {
  const bool password = kind_ == TextFieldKind::Password;
  // Views, so that a password is not copied.
  const std::string_view before = std::string_view(text_).substr(0, cursor_);
  const std::string_view after = std::string_view(text_).substr(cursor_);
  std::string result = password ? bullets(before) : std::string(before);
  result += password ? bullets(preedit_) : preedit_;
  caret = result.size();
  result += password ? bullets(after) : std::string(after);
  return result;
}

float TextField::caretPosition(const Appearance& appearance) const {
  std::size_t caret = 0;
  const std::string text = shown(caret);
  block_.set(text, textStyle(appearance, TextRole::Body, ColorRole::TextPrimary));
  return kPadding + block_.advance(caret);
}

std::optional<TextInputState> TextField::textInput() const {
  if (!systemKeyboard_) {
    return std::nullopt;
  }
  TextInputState state;
  state.password = kind_ == TextFieldKind::Password;
  if (!state.password) {
    state.surrounding = text_;
    state.cursor = state.anchor = static_cast<int>(cursor_);
  }
  const float caret = std::min(caretPosition(appearance()), size().width() - kPadding);
  const SkPoint origin = originInSurface();
  state.cursorRect =
      SkIRect::MakeXYWH(static_cast<int>(origin.x() + caret), static_cast<int>(origin.y()),
                        static_cast<int>(kCaretWidth), static_cast<int>(size().height()));
  return state;
}

void TextField::focusChanged() {
  if (!isFocused()) {
    preedit_.clear();
  }
  invalidate();
}

EventResult TextField::handle(const TouchEvent& event) {
  if (tap_.handle(event) && localBounds().contains(event.position.x(), event.position.y())) {
    focus();
  }
  return EventResult::Handled;
}

SkSize TextField::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 240;
  return {width, appearance.metrics.controlHeight};
}

void TextField::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const SkRect bounds = localBounds();
  const float radius = appearance.metrics.radiusSmall;
  fillRect(canvas, bounds, radius, appearance.color(ColorRole::SurfaceRaised));
  const bool focused = isFocused();
  const bool failed = !error_.empty() && text_.empty() && preedit_.empty();
  if (focused || failed) {
    strokeRect(canvas, bounds, radius,
               appearance.color(failed ? ColorRole::Error : ColorRole::Accent), kCaretWidth);
  }
  const float caret = caretPosition(appearance);
  // Long text scrolls so that the caret stays in view.
  const float shift = std::max(caret - (bounds.width() - kPadding), 0.0F);
  const int saved = canvas.save();
  canvas.clipRect(bounds.makeInset(kPadding / 2, 0));
  if (text_.empty() && preedit_.empty()) {
    TextBlock placeholder;
    placeholder.set(failed ? error_ : placeholder_,
                    textStyle(appearance, TextRole::Body,
                              failed ? ColorRole::Error : ColorRole::TextSecondary));
    placeholder.paint(canvas, bounds.makeInset(kPadding, 0));
  } else {
    canvas.translate(-shift, 0);
    block_.paint(canvas, SkRect::MakeXYWH(kPadding, 0, caret + bounds.width(), bounds.height()));
    canvas.translate(shift, 0);
  }
  if (focused) {
    // In an empty field it stands just before the placeholder.
    const bool empty = text_.empty() && preedit_.empty();
    const float x = empty ? caret - 2 * kCaretWidth : caret - shift;
    fillRect(canvas, SkRect::MakeXYWH(x, bounds.height() / 2 - 11, kCaretWidth, 22), 0,
             appearance.color(ColorRole::Accent));
  }
  canvas.restoreToCount(saved);
}

Semantics TextField::semantics() const {
  return {.role = Role::TextField,
          .label = placeholder_,
          .value = kind_ == TextFieldKind::Password ? std::string() : text_,
          .focused = isFocused()};
}

}  // namespace veyrune::toolkit
