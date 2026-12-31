// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Keyboard.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cctype>
#include <cmath>

#include "Interface/Components/Label.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"

namespace veyrune::toolkit {
namespace {

constexpr float kUnits = 10;  // a row is this many letter keys wide
constexpr std::chrono::milliseconds kRepeatDelay{400};
constexpr std::chrono::milliseconds kRepeatInterval{60};
// A second tap on Shift within this locks it.
constexpr std::chrono::milliseconds kDoubleTap{300};
// How long the highlight of a released key takes to fade.
constexpr float kGlowSeconds = 0.12F;
constexpr float kPressedShade = 0.18F;

using Action = Keyboard::Action;

struct Spec {
  Action action;
  std::string label;
  float units;
};

using Row = std::vector<Spec>;

// A key for each character.
Row characters(std::string_view labels) {
  Row row;
  for (const char c : labels) {
    row.push_back({Action::Type, std::string(1, c), 1});
  }
  return row;
}

void arrow(SkPathBuilder& path, float x, float y) {
  // An upward arrow, centred on x, y.
  path.moveTo(x, y - 9);
  path.lineTo(x + 9, y);
  path.lineTo(x + 4, y);
  path.lineTo(x + 4, y + 7);
  path.lineTo(x - 4, y + 7);
  path.lineTo(x - 4, y);
  path.lineTo(x - 9, y);
  path.close();
}

enum class Glyphs { Shift, Backspace, Return, Go };

// The drawings on the keys that type no character.
void symbol(SkCanvas& canvas, Glyphs glyph, const SkRect& key, SkColor color, bool filled) {
  SkPathBuilder path;
  const float x = key.centerX();
  const float y = key.centerY();
  switch (glyph) {
    case Glyphs::Shift:
      arrow(path, x, y);
      break;
    case Glyphs::Backspace:
      path.moveTo(x - 12, y);
      path.lineTo(x - 5, y - 8);
      path.lineTo(x + 11, y - 8);
      path.lineTo(x + 11, y + 8);
      path.lineTo(x - 5, y + 8);
      path.close();
      path.moveTo(x - 1, y - 4);
      path.lineTo(x + 7, y + 4);
      path.moveTo(x + 7, y - 4);
      path.lineTo(x - 1, y + 4);
      break;
    case Glyphs::Return:
      path.moveTo(x + 9, y - 7);
      path.lineTo(x + 9, y + 2);
      path.lineTo(x - 9, y + 2);
      path.moveTo(x - 4, y - 3);
      path.lineTo(x - 9, y + 2);
      path.lineTo(x - 4, y + 7);
      break;
    case Glyphs::Go:
      path.moveTo(x - 9, y);
      path.lineTo(x + 9, y);
      path.moveTo(x + 2, y - 7);
      path.lineTo(x + 9, y);
      path.lineTo(x + 2, y + 7);
      break;
  }
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(color);
  paint.setStyle(filled ? SkPaint::kStrokeAndFill_Style : SkPaint::kStroke_Style);
  paint.setStrokeWidth(1.8F);
  paint.setStrokeCap(SkPaint::kRound_Cap);
  paint.setStrokeJoin(SkPaint::kRound_Join);
  canvas.drawPath(path.detach(), paint);
}

}  // namespace

SkSize Keyboard::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 360;
  return {width, height(appearance.metrics.keyHeight)};
}

void Keyboard::layoutChildren(const Appearance& appearance) {
  keyHeight_ = appearance.metrics.keyHeight;
  rebuild();
}

void Keyboard::setPurpose(KeyboardPurpose purpose) {
  purpose_ = purpose;
  shift_ = Shift::Off;
  shiftTapped_.reset();
  reset();
  showLayer(KeyLayer::Letters);
}

void Keyboard::reset() {
  presses_.clear();
  glows_.clear();
  shiftFinger_.reset();
  repeat_.reset();
  invalidate();
}

void Keyboard::rebuild() {
  const char* comma = purpose_ == KeyboardPurpose::Email ? "@"
                      : purpose_ == KeyboardPurpose::Url ? "/"
                                                         : ",";
  std::vector<Row> rows = {characters("1234567890")};
  if (layer_ == KeyLayer::Letters) {
    Row third = {{Action::Shift, "", 1.5F}};
    for (const Spec& key : characters("zxcvbnm")) {
      third.push_back(key);
    }
    third.push_back({Action::Backspace, "", 1.5F});
    rows.push_back(characters("qwertyuiop"));
    rows.push_back(characters("asdfghjkl"));
    rows.push_back(std::move(third));
    rows.push_back({{Action::Symbols, "?123", 1.5F},
                    {Action::Type, comma, 1},
                    {Action::Space, "", 5},
                    {Action::Type, ".", 1},
                    {Action::Return, "", 1.5F}});
  } else {
    Row third = characters("[]{}\\|~`");
    third.push_back({Action::Backspace, "", 2});
    rows.push_back(characters("@#$%&-+()="));
    rows.push_back(characters("*\"':;!?<>^"));
    rows.push_back(std::move(third));
    rows.push_back({{Action::Letters, "ABC", 1.5F},
                    {Action::Type, ",", 1},
                    {Action::Type, "_", 1},
                    {Action::Space, "", 3},
                    {Action::Type, "/", 1},
                    {Action::Type, ".", 1},
                    {Action::Return, "", 1.5F}});
  }

  keys_.clear();
  const float unit = size().width() / kUnits;
  float y = kPadding;
  for (std::size_t line = 0; line < rows.size(); ++line) {
    const Row& row = rows[line];
    float units = 0;
    for (const Spec& key : row) {
      units += key.units;
    }
    float x = (kUnits - units) / 2 * unit;
    // The first and last rows can be touched up to the top and bottom edges.
    const float top = line == 0 ? 0 : y;
    const float bottom = line + 1 == rows.size() ? size().height() : y + keyHeight_;
    for (std::size_t i = 0; i < row.size(); ++i) {
      const float width = row[i].units * unit;
      // The outer keys of a short row can be touched up to the sides.
      const float left = i == 0 ? 0 : x;
      const float right = i + 1 == row.size() ? size().width() : x + width;
      keys_.push_back({row[i].action, row[i].label, SkRect::MakeLTRB(left, top, right, bottom),
                       SkRect::MakeXYWH(x, y, width, keyHeight_).makeInset(3, 4)});
      x += width;
    }
    y += keyHeight_;
  }
}

int Keyboard::keyAt(SkPoint point) const {
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    if (keys_[i].area.contains(point.x(), point.y())) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

std::string Keyboard::name(const Key& key) const {
  switch (key.action) {
    case Action::Type: {
      std::string label = key.label;
      if (shift_ != Shift::Off && label.size() == 1) {
        label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
      }
      return label;
    }
    case Action::Shift:
      return "Shift";
    case Action::Backspace:
      return "Backspace";
    case Action::Space:
      return "Space";
    case Action::Return:
      return "Return";
    case Action::Letters:
    case Action::Symbols:
      return key.label;
  }
  return key.label;
}

void Keyboard::showLayer(KeyLayer layer) {
  layer_ = layer;
  // The keys under any finger change with it, a held Backspace included.
  presses_.clear();
  glows_.clear();
  repeat_.reset();
  rebuild();
  invalidate();
}

void Keyboard::pressShift(int finger, std::chrono::milliseconds time) {
  const bool twice = shiftTapped_ && time - *shiftTapped_ < kDoubleTap;
  shift_ = shift_ == Shift::Off             ? Shift::Once
           : shift_ == Shift::Once && twice ? Shift::Locked
                                            : Shift::Off;
  shiftTapped_ =
      shift_ == Shift::Once ? std::optional<std::chrono::milliseconds>(time) : std::nullopt;
  shiftFinger_ = finger;
  shiftUsed_ = false;
  invalidate();
}

void Keyboard::releaseShift() {
  shiftFinger_.reset();
  // Held while letters were typed, it was a shift for those only.
  if (shiftUsed_) {
    shift_ = Shift::Off;
    shiftTapped_.reset();
    invalidate();
  }
}

void Keyboard::activate(const Key& key, std::vector<KeyEvent>& events) {
  KeyEvent event;
  event.pressed = true;
  switch (key.action) {
    case Action::Type:
    case Action::Space:
      event.text = key.action == Action::Space ? " " : name(key);
      events.push_back(event);
      shiftTapped_.reset();
      if (shiftFinger_) {
        shiftUsed_ = true;
      } else if (key.action == Action::Type && shift_ == Shift::Once && key.label.size() == 1 &&
                 std::isalpha(static_cast<unsigned char>(key.label.front())) != 0) {
        // Once is for the next letter: digits and signs leave it.
        shift_ = Shift::Off;
        invalidate();
      }
      break;
    case Action::Return:
      event.keysym = XKB_KEY_Return;
      events.push_back(event);
      break;
    case Action::Backspace:
      event.keysym = XKB_KEY_BackSpace;
      events.push_back(event);
      break;
    case Action::Shift:
      break;  // acts as it is pressed
    case Action::Letters:
      showLayer(KeyLayer::Letters);
      break;
    case Action::Symbols:
      showLayer(KeyLayer::Symbols);
      break;
  }
}

void Keyboard::send(const std::vector<KeyEvent>& events) const {
  if (events.empty()) {
    return;
  }
  // A copy, and nothing after it: the receiver may destroy the keyboard.
  if (const auto callback = typed_) {
    for (const KeyEvent& event : events) {
      callback(event);
    }
  }
}

void Keyboard::repeatBackspace(std::chrono::milliseconds delay) {
  repeat_ = after(delay, [this] {
    KeyEvent event;
    event.keysym = XKB_KEY_BackSpace;
    event.pressed = true;
    event.repeated = true;
    repeatBackspace(kRepeatInterval);
    send({event});
  });
}

void Keyboard::release(int key) {
  std::erase_if(glows_, [key](const Glow& glow) { return glow.key == key; });
  Glow glow{.key = key, .strength = Animator(1, 0.01F)};
  glow.strength.to(0, Curve::timed(kGlowSeconds));
  glows_.push_back(std::move(glow));
  animate();
}

bool Keyboard::onFrame(Time now) {
  bool moving = false;
  for (Glow& glow : glows_) {
    moving = glow.strength.advance(now) || moving;
    invalidate(keys_[static_cast<std::size_t>(glow.key)].area);
  }
  std::erase_if(glows_, [](const Glow& glow) { return !glow.strength.running(); });
  return moving;
}

EventResult Keyboard::handle(const TouchEvent& event) {
  std::vector<KeyEvent> events;
  const auto found = std::find_if(presses_.begin(), presses_.end(),
                                  [&event](const Press& press) { return press.id == event.id; });
  const auto redraw = [this](int key) {
    if (key >= 0 && static_cast<std::size_t>(key) < keys_.size()) {
      invalidate(keys_[static_cast<std::size_t>(key)].area);
    }
  };

  if (event.phase == TouchPhase::Down) {
    const int key = keyAt(event.position);
    if (key < 0) {
      return EventResult::Captured;
    }
    // A second finger types the key the first one still holds, in order.
    for (Press& press : presses_) {
      const Key& held = keys_[static_cast<std::size_t>(press.key)];
      if (!press.done && (held.action == Action::Type || held.action == Action::Space)) {
        press.done = true;
        activate(held, events);
      }
    }
    const Key touched = keys_[static_cast<std::size_t>(key)];
    const bool backspace = touched.action == Action::Backspace;
    presses_.push_back({event.id, key, backspace});
    redraw(key);
    if (backspace) {
      activate(touched, events);
      repeatBackspace(kRepeatDelay);
    } else if (touched.action == Action::Shift) {
      pressShift(event.id, event.time);
    }
  } else if (shiftFinger_ == event.id && event.phase != TouchPhase::Motion) {
    if (found != presses_.end()) {
      release(found->key);
      presses_.erase(found);
    }
    releaseShift();
  } else if (found != presses_.end()) {
    const Key held = keys_[static_cast<std::size_t>(found->key)];
    if (event.phase == TouchPhase::Motion) {
      // Sliding corrects a character before it is lifted.
      const int key = keyAt(event.position);
      if (key >= 0 && key != found->key && held.action == Action::Type &&
          keys_[static_cast<std::size_t>(key)].action == Action::Type) {
        redraw(found->key);
        found->key = key;
        redraw(key);
      }
    } else {
      const bool act = event.phase == TouchPhase::Up && !found->done;
      release(found->key);
      presses_.erase(found);
      if (held.action == Action::Backspace) {
        repeat_.reset();
      }
      if (act) {
        activate(held, events);
      }
    }
  }
  send(events);
  return EventResult::Captured;
}

void Keyboard::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const float radius = appearance.metrics.grid;
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    const Key& key = keys_[i];
    if (canvas.quickReject(key.area)) {
      continue;
    }
    const SkRect& cap = key.cap;
    float pressed = 0;
    for (const Glow& glow : glows_) {
      if (glow.key == static_cast<int>(i)) {
        pressed = std::clamp(glow.strength.value(), 0.0F, 1.0F);
      }
    }
    if (std::any_of(presses_.begin(), presses_.end(),
                    [i](const Press& press) { return press.key == static_cast<int>(i); })) {
      pressed = 1;
    }
    const bool types = key.action == Action::Type || key.action == Action::Space;
    ColorRole back = types ? ColorRole::Key : ColorRole::KeySpecial;
    ColorRole ink = ColorRole::TextPrimary;
    if (key.action == Action::Return || (key.action == Action::Shift && shift_ == Shift::Locked)) {
      back = ColorRole::Accent;
      ink = ColorRole::OnAccent;
    } else if (key.action == Action::Shift && shift_ == Shift::Once) {
      back = ColorRole::Key;
    }
    fillRect(canvas, cap, radius, appearance.color(back));
    if (pressed > 0) {
      fillRect(canvas, cap, radius,
               withAlpha(appearance.color(ColorRole::TextPrimary), kPressedShade * pressed));
    }

    const SkColor color = appearance.color(ink);
    switch (key.action) {
      case Action::Shift:
        symbol(canvas, Glyphs::Shift, cap, color, shift_ != Shift::Off);
        if (shift_ == Shift::Locked) {
          // The bar under the arrow: caps lock.
          SkPaint bar;
          bar.setColor(color);
          canvas.drawRect(SkRect::MakeXYWH(cap.centerX() - 6, cap.centerY() + 10, 12, 2), bar);
        }
        continue;
      case Action::Backspace:
        symbol(canvas, Glyphs::Backspace, cap, color, false);
        continue;
      case Action::Return:
        symbol(canvas,
               purpose_ == KeyboardPurpose::Password || purpose_ == KeyboardPurpose::Url
                   ? Glyphs::Go
                   : Glyphs::Return,
               cap, color, false);
        continue;
      case Action::Space:
        continue;
      case Action::Type:
      case Action::Letters:
      case Action::Symbols:
        break;
    }
    TextStyle style =
        textStyle(appearance, key.action == Action::Type ? TextRole::Key : TextRole::Label, ink);
    style.alignment = TextAlignment::Center;
    block_.set(name(key), style);
    block_.paint(canvas, cap);
  }
}

void Keyboard::collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const {
  View::collectSemantics(nodes, origin);
  if (!visible()) {
    return;
  }
  origin += SkPoint::Make(bounds().x(), bounds().y()) + offset();
  for (const Key& key : keys_) {
    nodes.push_back({{.role = Role::Key, .label = name(key), .enabled = enabled()},
                     key.area.makeOffset(origin.x(), origin.y())});
  }
}

}  // namespace veyrune::toolkit
