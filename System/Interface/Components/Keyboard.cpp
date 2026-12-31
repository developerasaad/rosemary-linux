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

constexpr int kRows = 4;
constexpr float kUnits = 10;  // a row is this many letter keys wide
constexpr float kPadding = 8;
constexpr std::chrono::milliseconds kRepeatDelay{400};
constexpr std::chrono::milliseconds kRepeatInterval{60};

using Action = Keyboard::Action;

struct Spec {
  Action action;
  std::string label;
  float units;
};

using Row = std::vector<Spec>;

// A key for each character.
Row letters(std::string_view characters) {
  Row row;
  for (const char c : characters) {
    row.push_back({Action::Type, std::string(1, c), 1});
  }
  return row;
}

Row symbolRow(Spec first) {
  Row row = {first};
  for (const char* symbol : {".", ",", "?", "!", "'"}) {
    row.push_back({Action::Type, symbol, 1.4F});
  }
  row.push_back({Action::Backspace, "", 1.5F});
  return row;
}

Row bottomRow(Spec layer) {
  return {layer,
          {Action::Type, ",", 1},
          {Action::Space, "", 4},
          {Action::Type, ".", 1},
          {Action::Return, "", 2}};
}

void arrow(SkPathBuilder& path, float x, float y) {
  // An upward arrow, centred on x, y.
  path.moveTo(x, y - 9);
  path.lineTo(x + 9, y);
  path.lineTo(x + 4, y);
  path.lineTo(x + 4, y + 8);
  path.lineTo(x - 4, y + 8);
  path.lineTo(x - 4, y);
  path.lineTo(x - 9, y);
  path.close();
}

// The drawings on the keys that type no character.
void symbol(SkCanvas& canvas, Action action, const SkRect& key, SkColor color, bool filled) {
  SkPathBuilder path;
  const float x = key.centerX();
  const float y = key.centerY();
  if (action == Action::Shift) {
    arrow(path, x, y);
  } else if (action == Action::Backspace) {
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
  } else {  // Return
    path.moveTo(x + 9, y - 7);
    path.lineTo(x + 9, y + 2);
    path.lineTo(x - 9, y + 2);
    path.moveTo(x - 4, y - 3);
    path.lineTo(x - 9, y + 2);
    path.lineTo(x - 4, y + 7);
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
  return {width, kRows * appearance.metrics.keyHeight + 2 * kPadding};
}

void Keyboard::layoutChildren(const Appearance& appearance) {
  keyHeight_ = appearance.metrics.keyHeight;
  rebuild();
}

void Keyboard::rebuild() {
  std::vector<Row> rows;
  if (layer_ == KeyLayer::Letters) {
    Row third = {{Action::Shift, "", 1.5F}};
    for (const Spec& key : letters("zxcvbnm")) {
      third.push_back(key);
    }
    third.push_back({Action::Backspace, "", 1.5F});
    rows = {letters("qwertyuiop"), letters("asdfghjkl"), third,
            bottomRow({Action::Symbols, "123", 2})};
  } else if (layer_ == KeyLayer::Symbols) {
    rows = {letters("1234567890"), letters("-/:;()$&@\""),
            symbolRow({Action::MoreSymbols, "#+=", 1.5F}), bottomRow({Action::Letters, "ABC", 2})};
  } else {
    rows = {letters("[]{}#%^*+="), letters("_\\|~<>`"), symbolRow({Action::Symbols, "123", 1.5F}),
            bottomRow({Action::Letters, "ABC", 2})};
  }

  keys_.clear();
  const float unit = size().width() / kUnits;
  float y = kPadding;
  for (const Row& row : rows) {
    float units = 0;
    for (const Spec& key : row) {
      units += key.units;
    }
    float x = (kUnits - units) / 2 * unit;
    for (std::size_t i = 0; i < row.size(); ++i) {
      const float width = row[i].units * unit;
      // The outer keys of a short row can be touched up to the sides.
      const float left = i == 0 ? 0 : x;
      const float right = i + 1 == row.size() ? size().width() : x + width;
      keys_.push_back({row[i].action, row[i].label,
                       SkRect::MakeLTRB(left, y, right, y + keyHeight_),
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
    case Action::MoreSymbols:
      return key.label;
  }
  return key.label;
}

void Keyboard::showLayer(KeyLayer layer) {
  layer_ = layer;
  presses_.clear();
  rebuild();
  invalidate();
}

void Keyboard::activate(const Key& key, std::vector<KeyEvent>& events) {
  KeyEvent event;
  event.pressed = true;
  switch (key.action) {
    case Action::Type:
    case Action::Space:
      event.text = key.action == Action::Space ? " " : name(key);
      events.push_back(event);
      // Shift applies to one letter.
      if (key.action == Action::Type && shift_ == Shift::Once) {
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
      // Off, one letter, then locked until tapped again.
      shift_ = shift_ == Shift::Off    ? Shift::Once
               : shift_ == Shift::Once ? Shift::Locked
                                       : Shift::Off;
      invalidate();
      break;
    case Action::Letters:
      showLayer(KeyLayer::Letters);
      break;
    case Action::Symbols:
      showLayer(KeyLayer::Symbols);
      break;
    case Action::MoreSymbols:
      showLayer(KeyLayer::MoreSymbols);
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
    }
  } else if (found != presses_.end()) {
    const Key held = keys_[static_cast<std::size_t>(found->key)];
    if (event.phase == TouchPhase::Motion) {
      // Sliding corrects the key before it is lifted.
      const int key = keyAt(event.position);
      if (key >= 0 && key != found->key && held.action != Action::Backspace &&
          keys_[static_cast<std::size_t>(key)].action != Action::Backspace) {
        redraw(found->key);
        found->key = key;
        redraw(key);
      }
    } else {
      const bool act = event.phase == TouchPhase::Up && !found->done;
      redraw(found->key);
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
    const bool held = std::any_of(presses_.begin(), presses_.end(), [i](const Press& press) {
      return press.key == static_cast<int>(i);
    });
    const bool types = key.action == Action::Type || key.action == Action::Space;
    const bool locked = key.action == Action::Shift && shift_ != Shift::Off;
    ColorRole back = types ? ColorRole::Key : ColorRole::KeySpecial;
    ColorRole ink = ColorRole::TextPrimary;
    if (key.action == Action::Return || (locked && shift_ == Shift::Locked)) {
      back = ColorRole::Accent;
      ink = ColorRole::OnAccent;
    } else if (locked) {
      back = ColorRole::Key;
      ink = ColorRole::Accent;
    }
    fillRect(canvas, cap, radius, appearance.color(back));
    if (held) {
      fillRect(canvas, cap, radius, withAlpha(appearance.color(ColorRole::TextPrimary), 0.16F));
    }
    if (key.action == Action::Shift || key.action == Action::Backspace ||
        key.action == Action::Return) {
      symbol(canvas, key.action, cap, appearance.color(ink), locked);
      continue;
    }
    if (key.action == Action::Space) {
      continue;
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
