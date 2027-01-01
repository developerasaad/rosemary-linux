// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/TextField.h"

#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>

#include "Interface/Components/DragPreview.h"
#include "Interface/Components/PressEffect.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"

namespace veyrune::toolkit {
namespace {

constexpr float kPadding = 16;
constexpr float kCaretWidth = 2;
constexpr float kCaretHeight = 22;
// How far focus lifts a field's fill towards the text colour, and an error
// tints it towards the error colour.
constexpr float kFocusLift = 0.06F;
constexpr float kErrorTint = 0.14F;
constexpr float kErrorOutline = 1.5F;
constexpr float kSelectionAlpha = 0.3F;
// The bullets of a password in a pill: larger, and apart.
constexpr float kPillBulletTracking = 3;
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
  anchor_.reset();
  moved();
}

void TextField::select(std::size_t from, std::size_t to) {
  to = std::min(to, text_.size());
  anchor_ = std::min(from, to);
  cursor_ = to;
  moved();
}

std::pair<std::size_t, std::size_t> TextField::selection() const {
  const std::size_t other = anchor_.value_or(cursor_);
  return {std::min(cursor_, other), std::max(cursor_, other)};
}

bool TextField::eraseSelection() {
  if (readOnly_ || !hasSelection()) {
    return false;
  }
  const auto [from, to] = selection();
  text_.erase(from, to - from);
  cursor_ = from;
  anchor_.reset();
  return true;
}

void TextField::moveTo(std::size_t position, bool extend) {
  if (!extend) {
    anchor_.reset();
  } else if (!anchor_) {
    anchor_ = cursor_;
  }
  cursor_ = position;
  moved();
}

bool TextField::handleShortcut(const KeyEvent& event) {
  const bool password = kind_ == TextFieldKind::Password;
  switch (event.keysym) {
    case XKB_KEY_a:
    case XKB_KEY_A:
      anchor_ = std::size_t{0};
      cursor_ = text_.size();
      moved();
      return true;
    case XKB_KEY_c:
    case XKB_KEY_C:
    case XKB_KEY_x:
    case XKB_KEY_X: {
      // A password never leaves the field.
      if (!password && clipboard_ && hasSelection() && host()) {
        const auto [from, to] = selection();
        host()->copy(text_.substr(from, to - from));
        if ((event.keysym == XKB_KEY_x || event.keysym == XKB_KEY_X) && eraseSelection()) {
          changed();
        }
      }
      return true;
    }
    case XKB_KEY_v:
    case XKB_KEY_V:
      if (clipboard_ && !readOnly_ && host()) {
        host()->paste([this, alive = std::weak_ptr<const bool>(alive_)](std::string pasted) {
          if (alive.expired()) {
            return;
          }
          // One line: the rest of several is left out.
          pasted.resize(std::min(pasted.find_first_of("\r\n"), pasted.size()));
          insert(pasted);
        });
      }
      return true;
    default:
      return false;
  }
}

std::size_t TextField::shownOffset(std::size_t position) const {
  if (kind_ != TextFieldKind::Password) {
    return position;
  }
  return bullets(std::string_view(text_).substr(0, position)).size();
}

void TextField::setLook(TextFieldLook look) {
  if (look != look_) {
    look_ = look;
    invalidate();
  }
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
  if (readOnly_ || text.empty()) {
    return;
  }
  eraseSelection();
  if (text_.size() + text.size() > kMaxBytes) {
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
    anchor_.reset();
    changed();
  }
}

bool TextField::handleKey(const KeyEvent& event) {
  if (!event.pressed) {
    return false;
  }
  if (event.control && !event.alt && !event.logo && handleShortcut(event)) {
    return true;
  }
  switch (event.keysym) {
    case XKB_KEY_BackSpace:
      if (eraseSelection()) {
        changed();
      } else {
        erase(previous(cursor_), cursor_);
      }
      return true;
    case XKB_KEY_Delete:
      if (eraseSelection()) {
        changed();
      } else {
        erase(cursor_, next(cursor_));
      }
      return true;
    case XKB_KEY_Left:
      moveTo(previous(cursor_), event.shift);
      return true;
    case XKB_KEY_Right:
      moveTo(next(cursor_), event.shift);
      return true;
    case XKB_KEY_Home:
      moveTo(0, event.shift);
      return true;
    case XKB_KEY_End:
      moveTo(text_.size(), event.shift);
      return true;
    case XKB_KEY_Tab:
    case XKB_KEY_ISO_Left_Tab:
      // Moves the focus, which the scene does.
      return false;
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
  if (!event.commit.empty() && eraseSelection()) {
    changed();
  }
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

TextStyle TextField::style(const Appearance& appearance, ColorRole color) const {
  const bool bullets = look_ == TextFieldLook::Pill && kind_ == TextFieldKind::Password &&
                       color == ColorRole::TextPrimary;
  TextStyle made = textStyle(appearance, bullets ? TextRole::Title : TextRole::Body, color);
  if (bullets) {
    made.format.tracking = kPillBulletTracking;
  }
  return made;
}

float TextField::textStart() const {
  if (look_ != TextFieldLook::Pill) {
    return kPadding;
  }
  const float width = block_.text().empty() ? 0 : block_.measure(size().width()).width();
  return std::max((size().width() - width) / 2, kPadding);
}

float TextField::cornerRadius(const Appearance& appearance) const {
  return look_ == TextFieldLook::Pill ? size().height() / 2 : appearance.metrics.radiusSmall;
}

float TextField::caretPosition(const Appearance& appearance) const {
  std::size_t caret = 0;
  const std::string text = shown(caret);
  block_.set(text, style(appearance, ColorRole::TextPrimary));
  return textStart() + block_.advance(caret);
}

std::optional<TextInputState> TextField::textInput() const {
  if (!systemKeyboard_) {
    return std::nullopt;
  }
  TextInputState state;
  state.password = kind_ == TextFieldKind::Password;
  if (!state.password) {
    state.surrounding = text_;
    state.cursor = static_cast<int>(cursor_);
    state.anchor = static_cast<int>(anchor_.value_or(cursor_));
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
    anchor_.reset();
  }
  invalidate();
}

std::size_t TextField::positionAt(float x) const {
  const float caret = caretPosition(appearance());  // also lays the text out
  const float shift = std::max(caret - (size().width() - kPadding), 0.0F);
  const float start = textStart();
  std::size_t best = 0;
  float nearest = std::numeric_limits<float>::infinity();
  for (std::size_t at = 0;; at = next(at)) {
    const float distance = std::abs(start + block_.advance(shownOffset(at)) - shift - x);
    if (distance < nearest) {
      nearest = distance;
      best = at;
    }
    if (at >= text_.size()) {
      return best;
    }
  }
}

EventResult TextField::handle(const TouchEvent& event) {
  // A selection that may leave the field is dragged once held, or by a mouse.
  if (event.phase == TouchPhase::Down && kind_ != TextFieldKind::Password && clipboard_ &&
      hasSelection()) {
    const std::size_t at = positionAt(event.position.x());
    const auto [from, to] = selection();
    if (at >= from && at <= to) {
      hold_.press(event);
      if (event.id != kPointerId) {
        holdTimer_ = after(HoldRecognizer::kHold, [this] {
          holdTimer_.reset();
          if (hold_.hold()) {
            tap_.cancel();
            if (ViewHost* target = host()) {
              target->claimTouches(*this);
            }
          }
        });
      }
    }
  } else if (hold_.follows(event.id)) {
    const HoldRecognizer::Outcome outcome = hold_.handle(event);
    if (!hold_.follows(event.id)) {
      holdTimer_.reset();
    }
    if (outcome == HoldRecognizer::Outcome::Drag) {
      tap_.cancel();
      dragSelection(event.id);
      return EventResult::Captured;
    }
  }
  if (tap_.handle(event) && localBounds().contains(event.position.x(), event.position.y())) {
    const std::size_t at = positionAt(event.position.x());
    anchor_.reset();
    cursor_ = at;
    invalidate();
    focus();
  }
  return event.phase == TouchPhase::Down && event.id == kPointerId && hold_.follows(event.id)
             ? EventResult::Captured
             : EventResult::Handled;
}

void TextField::dragSelection(int touch) {
  const auto [from, to] = selection();
  const std::string chosen = text_.substr(from, to - from);
  DragContent content;
  content.formats = {{kTextDragType, chosen}, {kPlainDragType, chosen}, {"UTF8_STRING", chosen}};
  setTextPreview(content, chosen, appearance());
  if (ViewHost* target = host()) {
    target->startDrag(*this, touch, std::move(content));
  }
}

bool TextField::takesDrop(const Drag& drag) const {
  return enabled() && !readOnly_ && clipboard_ && carriesText(drag);
}

std::optional<DragAction> TextField::dragOver(const Drag& drag, SkPoint point) {
  if (!takesDrop(drag)) {
    return std::nullopt;
  }
  if (const std::size_t at = positionAt(point.x()); dropAt_ != at) {
    dropAt_ = at;
    invalidate();
  }
  return DragAction::Copy;
}

void TextField::dragLeft() {
  if (dropAt_) {
    dropAt_.reset();
    invalidate();
  }
}

void TextField::dropped(const Drag& drag, SkPoint point) {
  if (!takesDrop(drag)) {
    return;
  }
  std::string text;
  for (const std::string& item : droppedItems(drag)) {
    text += text.empty() ? item : " " + item;
  }
  // One line: the rest of several is left out.
  text.resize(std::min(text.find_first_of("\r\n"), text.size()));
  cursor_ = std::min(dropAt_.value_or(positionAt(point.x())), text_.size());
  anchor_.reset();
  dropAt_.reset();
  insert(text);
  invalidate();
}

SkSize TextField::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 240;
  return {width, appearance.metrics.controlHeight};
}

void TextField::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const SkRect bounds = localBounds();
  const float radius = cornerRadius(appearance);
  const bool focused = isFocused();
  const bool failed = !error_.empty() && text_.empty() && preedit_.empty();
  const int whole = canvas.save();
  if (!enabled()) {
    canvas.saveLayerAlphaf(nullptr, kDisabled);
  }
  SkColor fill = appearance.color(look_ == TextFieldLook::Pill ? ColorRole::Material
                                                               : ColorRole::SurfaceRaised);
  // A light pill stands on its wallpaper by being lighter than it, which the
  // lift would take away.
  if (focused && !readOnly_ && (look_ != TextFieldLook::Pill || appearance.dark)) {
    fill = mixColors(fill, appearance.color(ColorRole::TextPrimary), kFocusLift);
  }
  if (failed) {
    fill = mixColors(fill, appearance.color(ColorRole::Error), kErrorTint);
  }
  fillRect(canvas, bounds, radius, fill);
  if (failed) {
    strokeRect(canvas, bounds, radius, appearance.color(ColorRole::Error), kErrorOutline);
  } else if (focused && host() && host()->focusVisible()) {
    strokeRect(canvas, bounds, radius, appearance.color(ColorRole::Accent), kCaretWidth);
  }

  const float caret = caretPosition(appearance);
  // Long text scrolls so that the caret stays in view.
  const float shift = std::max(caret - (bounds.width() - kPadding), 0.0F);
  const int saved = canvas.save();
  canvas.clipRect(bounds.makeInset(kPadding / 2, 0));
  const bool empty = text_.empty() && preedit_.empty();
  float x = caret - shift;
  if (empty) {
    TextBlock placeholder;
    TextStyle made = style(appearance, failed ? ColorRole::Error : ColorRole::TextSecondary);
    if (look_ == TextFieldLook::Pill) {
      made.alignment = TextAlignment::Center;
    }
    placeholder.set(failed ? error_ : placeholder_, made);
    const SkRect room = bounds.makeInset(kPadding, 0);
    placeholder.paint(canvas, room);
    // In an empty field it stands just before the placeholder.
    x = look_ == TextFieldLook::Pill
            ? room.centerX() - placeholder.measure(room.width()).width() / 2 - 2 * kCaretWidth
            : caret - 2 * kCaretWidth;
  } else {
    canvas.translate(-shift, 0);
    const float start = textStart();
    if (focused && hasSelection() && preedit_.empty()) {
      const auto [from, to] = selection();
      const float left = start + block_.advance(shownOffset(from));
      const float right = start + block_.advance(shownOffset(to));
      fillRect(
          canvas,
          SkRect::MakeXYWH(left, (bounds.height() - kCaretHeight) / 2, right - left, kCaretHeight),
          0, withAlpha(appearance.color(ColorRole::Accent), kSelectionAlpha));
    }
    block_.paint(canvas, SkRect::MakeXYWH(start, 0, caret + bounds.width(), bounds.height()));
    canvas.translate(shift, 0);
  }
  if (dropAt_) {
    x = textStart() + block_.advance(shownOffset(std::min(*dropAt_, text_.size()))) - shift;
  }
  if (dropAt_ || (focused && !readOnly_)) {
    fillRect(canvas,
             SkRect::MakeXYWH(x, (bounds.height() - kCaretHeight) / 2, kCaretWidth, kCaretHeight),
             0, appearance.color(ColorRole::Accent));
  }
  canvas.restoreToCount(saved);
  canvas.restoreToCount(whole);
}

Semantics TextField::semantics() const {
  return {.role = Role::TextField,
          .label = placeholder_,
          .value = kind_ == TextFieldKind::Password ? std::string() : text_,
          .focused = isFocused()};
}

}  // namespace veyrune::toolkit
