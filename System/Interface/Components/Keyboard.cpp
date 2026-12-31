// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/Keyboard.h"

#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <tuple>
#include <utility>

#include "Interface/Components/Label.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Shapes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"

namespace veyrune::toolkit {
namespace {

constexpr float kUnits = 10;  // a row is this many letter keys wide
constexpr std::chrono::milliseconds kRepeatDelay{400};
constexpr std::chrono::milliseconds kRepeatInterval{60};
// A second tap on a modifier within this locks it.
constexpr std::chrono::milliseconds kDoubleTap{300};
// A rail key held this long is pressed; before, the finger may scroll the rail.
constexpr std::chrono::milliseconds kRailHold{300};
// How long the highlight of a released key takes to fade.
constexpr float kGlowSeconds = 0.12F;
constexpr float kPressedShade = 0.18F;
// The finger that taps a rail modifier for a moment.
constexpr int kTapFinger = -1;

using Action = Keyboard::Action;
using Modifier = Keyboard::Modifier;
using Latch = Keyboard::Latch;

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

struct RailSpec {
  const char* label;
  const char* name;
  std::uint32_t keysym;  // 0 for a modifier
  Modifier modifier;
};

constexpr RailSpec modifierKey(const char* label, Modifier modifier) {
  return {label, label, 0, modifier};
}

constexpr RailSpec plainKey(const char* label, const char* name, std::uint32_t keysym) {
  return {label, name, keysym, Modifier::Shift};
}

constexpr std::array<RailSpec, 27> kRailKeys = {{
    modifierKey("Ctrl", Modifier::Control),
    modifierKey("Alt", Modifier::Alt),
    modifierKey("Shift", Modifier::Shift),
    modifierKey("Super", Modifier::Super),
    plainKey("Esc", "Escape", XKB_KEY_Escape),
    plainKey("Tab", "Tab", XKB_KEY_Tab),
    plainKey("\u2190", "Left", XKB_KEY_Left),
    plainKey("\u2193", "Down", XKB_KEY_Down),
    plainKey("\u2191", "Up", XKB_KEY_Up),
    plainKey("\u2192", "Right", XKB_KEY_Right),
    plainKey("Home", "Home", XKB_KEY_Home),
    plainKey("End", "End", XKB_KEY_End),
    plainKey("PgUp", "Page up", XKB_KEY_Page_Up),
    plainKey("PgDn", "Page down", XKB_KEY_Page_Down),
    plainKey("Del", "Delete", XKB_KEY_Delete),
    plainKey("F1", "F1", XKB_KEY_F1),
    plainKey("F2", "F2", XKB_KEY_F2),
    plainKey("F3", "F3", XKB_KEY_F3),
    plainKey("F4", "F4", XKB_KEY_F4),
    plainKey("F5", "F5", XKB_KEY_F5),
    plainKey("F6", "F6", XKB_KEY_F6),
    plainKey("F7", "F7", XKB_KEY_F7),
    plainKey("F8", "F8", XKB_KEY_F8),
    plainKey("F9", "F9", XKB_KEY_F9),
    plainKey("F10", "F10", XKB_KEY_F10),
    plainKey("F11", "F11", XKB_KEY_F11),
    plainKey("F12", "F12", XKB_KEY_F12),
}};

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

enum class Glyphs { Shift, Backspace, Return, Go, Dismiss };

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
    case Glyphs::Dismiss:
      path.moveTo(x - 7, y - 3);
      path.lineTo(x, y + 4);
      path.lineTo(x + 7, y - 3);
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

// The colours of a key that latches.
std::pair<ColorRole, ColorRole> latchColors(Latch latch, ColorRole plain) {
  switch (latch) {
    case Latch::Off:
      break;
    case Latch::Once:
      return {ColorRole::Key, ColorRole::Accent};
    case Latch::Locked:
      return {ColorRole::Accent, ColorRole::OnAccent};
  }
  return {plain, ColorRole::TextPrimary};
}

}  // namespace

// A key of the rail. It acts when it is let go, or once held long enough that the
// finger is not scrolling the rail.
class Keyboard::RailKey final : public View {
 public:
  RailKey(Keyboard& keyboard, const RailSpec& spec) : keyboard_(keyboard), spec_(spec) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override {
    const SkRect cap = localBounds().makeInset(2, 4);
    const Latch latch = spec_.keysym == 0 ? keyboard_.latch(spec_.modifier) : Latch::Off;
    const auto [back, ink] = latchColors(latch, ColorRole::KeySpecial);
    fillRect(canvas, cap, appearance.metrics.grid, appearance.color(back));
    if (finger_) {
      fillRect(canvas, cap, appearance.metrics.grid,
               withAlpha(appearance.color(ColorRole::TextPrimary), kPressedShade));
    }
    TextStyle style = textStyle(appearance, TextRole::Label, ink);
    style.alignment = TextAlignment::Center;
    block_.set(spec_.label, style);
    block_.paint(canvas, cap);
  }

  EventResult handle(const TouchEvent& event) override {
    if (event.phase == TouchPhase::Down) {
      if (finger_) {
        return EventResult::Handled;
      }
      finger_ = event.id;
      held_ = false;
      hold_ = after(kRailHold, [this, time = event.time] {
        held_ = true;
        if (spec_.keysym == 0) {
          keyboard_.pressModifier(spec_.modifier, *finger_, time);
        } else {
          keyboard_.press(spec_.keysym);
          keyboard_.repeat(spec_.keysym, kRepeatDelay);
          keyboard_.flush();
        }
      });
      invalidate();
    } else if (finger_ == event.id && event.phase != TouchPhase::Motion) {
      // Lifted elsewhere, it was not tapped.
      release(event.phase == TouchPhase::Up &&
                  localBounds().contains(event.position.x(), event.position.y()),
              event.time);
    }
    // A pressed key is the finger's: the rail no longer scrolls under it.
    return held_ && finger_ == event.id ? EventResult::Captured : EventResult::Handled;
  }

  // Forgets its finger; the keyboard has let go of whatever it pressed.
  void cancel() {
    finger_.reset();
    hold_.reset();
    held_ = false;
    invalidate();
  }

  Semantics semantics() const override { return {.role = Role::Key, .label = spec_.name}; }

 protected:
  SkSize onMeasure(const Constraints&, const Appearance& appearance) override {
    block_.set(spec_.label, textStyle(appearance, TextRole::Label, ColorRole::TextPrimary));
    return {std::max(block_.measure(200).width() + 20, appearance.metrics.minTouch), kRail};
  }

 private:
  void release(bool tapped, std::chrono::milliseconds time) {
    hold_.reset();
    const bool held = std::exchange(held_, false);
    finger_.reset();
    invalidate();
    if (spec_.keysym == 0) {
      if (held) {
        keyboard_.releaseModifier(spec_.modifier);
      } else if (tapped) {
        keyboard_.pressModifier(spec_.modifier, kTapFinger, time);
        keyboard_.releaseModifier(spec_.modifier);
      }
    } else if (held) {
      keyboard_.letGo(spec_.keysym);
    } else if (tapped) {
      keyboard_.stroke(spec_.keysym);
    }
    keyboard_.flush();
  }

  Keyboard& keyboard_;
  const RailSpec& spec_;
  std::optional<int> finger_;
  bool held_ = false;
  foundation::Source hold_;
  mutable TextBlock block_;
};

Keyboard::Keyboard(std::function<void(const KeyEvent&)> onKey, Options options)
    : typed_(std::move(onKey)), options_(options) {
  if (options_.shortcuts) {
    buildRail();
  }
}

void Keyboard::buildRail() {
  auto& rail = emplace<ScrollView>(Axis::Horizontal);
  auto& row = rail.setContent(std::make_unique<Linear>(Axis::Horizontal, 2.0F));
  for (const RailSpec& spec : kRailKeys) {
    railKeys_.push_back(&row.emplace<RailKey>(*this, spec));
  }
  rail_ = &rail;
}

SkSize Keyboard::onMeasure(const Constraints& constraints, const Appearance& appearance) {
  const float width = std::isfinite(constraints.maxWidth) ? constraints.maxWidth : 360;
  if (rail_) {
    rail_->measure({width, kRail}, appearance);
  }
  return {width, height(appearance.metrics.keyHeight, options_)};
}

void Keyboard::layoutChildren(const Appearance& appearance) {
  keyHeight_ = appearance.metrics.keyHeight;
  if (rail_) {
    rail_->measure({size().width(), kRail}, appearance);
    rail_->arrange(SkRect::MakeXYWH(4, 0, size().width() - 8, kRail), appearance);
  }
  rebuild();
}

void Keyboard::setPurpose(KeyboardPurpose purpose) {
  purpose_ = purpose;
  reset();
  showLayer(KeyLayer::Letters);
}

void Keyboard::reset() {
  repeat_.reset();
  presses_.clear();
  glows_.clear();
  for (RailKey* key : railKeys_) {
    key->cancel();
  }
  // Released before the modifiers go, as they were pressed with them.
  for (const std::uint32_t keysym : std::set<std::uint32_t>(down_)) {
    letGo(keysym);
  }
  mods_ = {};
  invalidate();
  flush();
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
  const float first = options_.shortcuts ? kRail : 0;
  const float end = options_.shortcuts ? size().height() - kStrip : size().height();
  float y = first + kPadding;
  for (std::size_t line = 0; line < rows.size(); ++line) {
    const Row& row = rows[line];
    float units = 0;
    for (const Spec& key : row) {
      units += key.units;
    }
    float x = (kUnits - units) / 2 * unit;
    // The first and last rows can be touched up to the edges of the keys' part.
    const float top = line == 0 ? first : y;
    const float bottom = line + 1 == rows.size() && !options_.shortcuts ? end : y + keyHeight_;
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
  if (options_.shortcuts) {
    keys_.push_back({Action::Dismiss, "", SkRect::MakeLTRB(0, y, 72, size().height()),
                     SkRect::MakeXYWH(14, end + 3, 44, kStrip - 6)});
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
      if (latch(Modifier::Shift) != Latch::Off && label.size() == 1) {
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
    case Action::Dismiss:
      return "Hide keyboard";
    case Action::Letters:
    case Action::Symbols:
      return key.label;
  }
  return key.label;
}

void Keyboard::showLayer(KeyLayer layer) {
  layer_ = layer;
  // The keys under any finger change with it, a held Backspace or Shift included.
  for (const Press& each : presses_) {
    if (keys_[static_cast<std::size_t>(each.key)].action == Action::Shift) {
      releaseModifier(Modifier::Shift);
    }
  }
  presses_.clear();
  glows_.clear();
  repeat_.reset();
  for (const std::uint32_t keysym : std::set<std::uint32_t>(down_)) {
    letGo(keysym);
  }
  rebuild();
  invalidate();
}

void Keyboard::pressModifier(Modifier modifier, int finger, std::chrono::milliseconds time) {
  ModifierState& state = mods_[index(modifier)];
  const bool twice = state.tapped && time - *state.tapped < kDoubleTap;
  state.latch = state.latch == Latch::Off             ? Latch::Once
                : state.latch == Latch::Once && twice ? Latch::Locked
                                                      : Latch::Off;
  state.tapped =
      state.latch == Latch::Once ? std::optional<std::chrono::milliseconds>(time) : std::nullopt;
  state.finger = finger;
  state.used = false;
  invalidate();
}

void Keyboard::releaseModifier(Modifier modifier) {
  ModifierState& state = mods_[index(modifier)];
  state.finger.reset();
  // Held while keys were typed, it applied to those only.
  if (std::exchange(state.used, false)) {
    state.latch = Latch::Off;
    state.tapped.reset();
    invalidate();
  }
}

bool Keyboard::active(Modifier modifier) const {
  const ModifierState& state = mods_[index(modifier)];
  return state.latch != Latch::Off || state.finger.has_value();
}

void Keyboard::consume(bool shiftToo) {
  for (std::size_t i = 0; i < mods_.size(); ++i) {
    ModifierState& state = mods_[i];
    state.tapped.reset();
    if (state.finger) {
      state.used = true;
    } else if (state.latch == Latch::Once && (shiftToo || i != index(Modifier::Shift))) {
      state.latch = Latch::Off;
      invalidate();
    }
  }
}

void Keyboard::flush() {
  const std::vector<KeyEvent> events = std::exchange(pending_, {});
  const bool hide = std::exchange(dismissed_, false);
  if (events.empty() && !hide) {
    return;
  }
  // Copies, and nothing of the keyboard is read after them.
  const auto typed = typed_;
  const auto dismiss = dismiss_;
  if (typed) {
    for (const KeyEvent& event : events) {
      typed(event);
    }
  }
  if (hide && dismiss) {
    dismiss();
  }
}

void Keyboard::press(std::uint32_t keysym, bool repeated) {
  down_.insert(keysym);
  send({.keysym = keysym,
        .pressed = true,
        .control = active(Modifier::Control),
        .shift = active(Modifier::Shift),
        .repeated = repeated,
        .alt = active(Modifier::Alt),
        .logo = active(Modifier::Super)});
}

void Keyboard::letGo(std::uint32_t keysym) {
  repeat_.reset();
  if (down_.erase(keysym) == 0) {
    return;
  }
  const KeyEvent event{.keysym = keysym,
                       .pressed = false,
                       .control = active(Modifier::Control),
                       .shift = active(Modifier::Shift),
                       .alt = active(Modifier::Alt),
                       .logo = active(Modifier::Super)};
  // Backspace corrects what was typed: Shift waits for the next letter.
  consume(keysym != XKB_KEY_BackSpace);
  send(event);
}

void Keyboard::stroke(std::uint32_t keysym) {
  press(keysym);
  letGo(keysym);
}

void Keyboard::activate(const Key& key) {
  switch (key.action) {
    case Action::Type:
    case Action::Space: {
      if (active(Modifier::Control) || active(Modifier::Alt) || active(Modifier::Super)) {
        // A combination is the key itself, as on a computer keyboard: the
        // keysym of an ASCII character is its code.
        stroke(key.action == Action::Space
                   ? static_cast<std::uint32_t>(XKB_KEY_space)
                   : static_cast<std::uint32_t>(static_cast<unsigned char>(key.label.front())));
        return;
      }
      const std::string text = key.action == Action::Space ? " " : name(key);
      // Once applies to the next letter: digits and signs leave Shift.
      consume(key.action == Action::Type && key.label.size() == 1 &&
              std::isalpha(static_cast<unsigned char>(key.label.front())) != 0);
      send({.text = text, .pressed = true});
      return;
    }
    case Action::Return:
      stroke(XKB_KEY_Return);
      return;
    case Action::Dismiss:
      dismissed_ = true;
      return;
    case Action::Letters:
      showLayer(KeyLayer::Letters);
      return;
    case Action::Symbols:
      showLayer(KeyLayer::Symbols);
      return;
    case Action::Shift:
    case Action::Backspace:
      return;  // act as they are pressed
  }
}

// For the interface's own fields: applications repeat held keys themselves.
void Keyboard::repeat(std::uint32_t keysym, std::chrono::milliseconds delay) {
  repeat_ = after(delay, [this, keysym] {
    repeat(keysym, kRepeatInterval);
    press(keysym, true);
    flush();
  });
}

void Keyboard::glow(int key) {
  std::erase_if(glows_, [key](const Glow& each) { return each.key == key; });
  Glow made{.key = key, .strength = Animator(1, 0.01F)};
  made.strength.to(0, Curve::timed(kGlowSeconds));
  glows_.push_back(std::move(made));
  animate();
}

bool Keyboard::onFrame(Time now) {
  bool moving = false;
  for (Glow& each : glows_) {
    moving = each.strength.advance(now) || moving;
    invalidate(keys_[static_cast<std::size_t>(each.key)].area);
  }
  std::erase_if(glows_, [](const Glow& each) { return !each.strength.running(); });
  return moving;
}

EventResult Keyboard::handle(const TouchEvent& event) {
  const auto found = std::find_if(presses_.begin(), presses_.end(),
                                  [&event](const Press& each) { return each.id == event.id; });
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
    std::vector<Key> waiting;
    for (Press& each : presses_) {
      const Key& held = keys_[static_cast<std::size_t>(each.key)];
      if (!each.done && (held.action == Action::Type || held.action == Action::Space)) {
        each.done = true;
        waiting.push_back(held);
      }
    }
    const Key touched = keys_[static_cast<std::size_t>(key)];
    const bool backspace = touched.action == Action::Backspace;
    presses_.push_back({event.id, key, backspace});
    redraw(key);
    for (const Key& earlier : waiting) {
      activate(earlier);
    }
    if (backspace) {
      press(XKB_KEY_BackSpace);
      repeat(XKB_KEY_BackSpace, kRepeatDelay);
    } else if (touched.action == Action::Shift) {
      pressModifier(Modifier::Shift, event.id, event.time);
    }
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
      glow(found->key);
      presses_.erase(found);
      if (held.action == Action::Backspace) {
        letGo(XKB_KEY_BackSpace);
      } else if (held.action == Action::Shift) {
        releaseModifier(Modifier::Shift);
      } else if (act) {
        activate(held);
      }
    }
  }
  flush();
  return EventResult::Captured;
}

void Keyboard::paint(SkCanvas& canvas, const Appearance& appearance) const {
  const float radius = appearance.metrics.grid;
  const Latch shift = latch(Modifier::Shift);
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    const Key& key = keys_[i];
    if (canvas.quickReject(key.area)) {
      continue;
    }
    const SkRect& cap = key.cap;
    float pressed = 0;
    for (const Glow& each : glows_) {
      if (each.key == static_cast<int>(i)) {
        pressed = std::clamp(each.strength.value(), 0.0F, 1.0F);
      }
    }
    if (std::any_of(presses_.begin(), presses_.end(),
                    [i](const Press& each) { return each.key == static_cast<int>(i); })) {
      pressed = 1;
    }
    const bool types = key.action == Action::Type || key.action == Action::Space;
    ColorRole back = types ? ColorRole::Key : ColorRole::KeySpecial;
    ColorRole ink = ColorRole::TextPrimary;
    if (key.action == Action::Return) {
      back = ColorRole::Accent;
      ink = ColorRole::OnAccent;
    } else if (key.action == Action::Shift) {
      std::tie(back, ink) = latchColors(shift, ColorRole::KeySpecial);
    }
    // The chevron shows without a cap until it is touched.
    if (key.action != Action::Dismiss) {
      fillRect(canvas, cap, radius, appearance.color(back));
    }
    if (pressed > 0) {
      fillRect(canvas, cap, radius,
               withAlpha(appearance.color(ColorRole::TextPrimary), kPressedShade * pressed));
    }

    const SkColor color = appearance.color(ink);
    switch (key.action) {
      case Action::Shift:
        symbol(canvas, Glyphs::Shift, cap, color, shift != Latch::Off);
        if (shift == Latch::Locked) {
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
      case Action::Dismiss:
        symbol(canvas, Glyphs::Dismiss, cap, appearance.color(ColorRole::TextSecondary), false);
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
