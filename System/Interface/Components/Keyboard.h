// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// What the field being typed into holds, which decides the keys around the space
// bar and what Enter shows.
enum class KeyboardPurpose { Text, Password, Email, Url };

struct KeyboardOptions {
  // The rail of computer keys and the chevron that puts the keyboard away.
  bool shortcuts = false;
};

// The on-screen keyboard, for the built-in screens and for applications: a row of
// numbers above letters or symbols. It types every printable ASCII character.
//
// The keyboard for applications also has a rail of the keys a computer keyboard
// has, which scrolls sideways, and a chevron that puts the keyboard away. Its
// modifiers, Shift included, apply to whatever key comes next, or stay when
// tapped twice; it reports presses and releases as a hardware keyboard would.
// The keyboard that types a password to unlock has neither.
//
// Ten keys share the width, so on a phone a letter key is narrower than the other
// touch targets; it is as tall as them instead, the keys have no gaps between
// their touch areas, and the outer ones reach the edges.
class Keyboard : public View {
 public:
  enum class Action { Type, Shift, Backspace, Space, Return, Letters, Symbols, Dismiss };
  enum class Modifier { Shift, Control, Alt, Super };
  // Once: the next key only. Locked: every key until tapped again.
  enum class Latch { Off, Once, Locked };

  using Options = KeyboardOptions;

  static constexpr int kRows = 5;
  static constexpr float kPadding = 6;
  static constexpr float kRail = 44;
  static constexpr float kStrip = 38;  // below the keys, for the chevron
  static constexpr float height(float keyHeight, Options options = {}) {
    return kRows * keyHeight + 2 * kPadding + (options.shortcuts ? kRail + kStrip : 0);
  }

  struct Key {
    Action action;
    std::string label;  // the text that a Type key types
    SkRect area;        // where it can be touched
    SkRect cap;         // where it is drawn
  };

  // The events a key stands for, as a hardware keyboard would send them.
  explicit Keyboard(std::function<void(const KeyEvent&)> onKey, Options options = {});

  // Also starts again on the letters, without modifiers.
  void setPurpose(KeyboardPurpose purpose);
  // Lets go of every key and modifier, as when the keyboard leaves the screen.
  void reset();
  void setOnDismiss(std::function<void()> callback) { dismiss_ = std::move(callback); }

  const std::vector<Key>& keys() const { return keys_; }
  Latch latch(Modifier modifier) const { return mods_[index(modifier)].latch; }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  bool onFrame(Time now) override;
  Semantics semantics() const override { return {.role = Role::Keyboard, .label = "Keyboard"}; }
  void collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  class RailKey;
  enum class KeyLayer { Letters, Symbols };

  // A finger that is on a key of the grid.
  struct Press {
    int id;
    int key;
    bool done;  // the key already acted
  };
  // The highlight that a released key still shows.
  struct Glow {
    int key;
    Animator strength;
  };
  struct ModifierState {
    Latch latch = Latch::Off;
    std::optional<int> finger;                        // on its key
    bool used = false;                                // keys went while it was held
    std::optional<std::chrono::milliseconds> tapped;  // on the touch clock
  };

  static constexpr std::size_t index(Modifier modifier) {
    return static_cast<std::size_t>(modifier);
  }

  void buildRail();
  void rebuild();
  int keyAt(SkPoint point) const;
  std::string name(const Key& key) const;
  void activate(const Key& key);
  void pressModifier(Modifier modifier, int finger, std::chrono::milliseconds time);
  void releaseModifier(Modifier modifier);
  bool active(Modifier modifier) const;
  // A key that is not typed text, with the modifiers in force.
  void press(std::uint32_t keysym, bool repeated = false);
  void letGo(std::uint32_t keysym);
  void stroke(std::uint32_t keysym);
  // The modifiers that applied to a key go, unless held or locked.
  void consume(bool shiftToo);
  void showLayer(KeyLayer layer);
  void glow(int key);
  void repeat(std::uint32_t keysym, std::chrono::milliseconds delay);
  void send(KeyEvent event) { pending_.push_back(std::move(event)); }
  // Hands on the events and the request to hide, as the very last step: the
  // receiver may destroy the keyboard.
  void flush();

  std::function<void(const KeyEvent&)> typed_;
  std::function<void()> dismiss_;
  Options options_;
  View* rail_ = nullptr;
  std::vector<RailKey*> railKeys_;
  std::vector<Key> keys_;
  std::vector<Press> presses_;
  std::vector<Glow> glows_;
  std::array<ModifierState, 4> mods_{};
  std::set<std::uint32_t> down_;  // pressed and not yet released
  std::vector<KeyEvent> pending_;
  bool dismissed_ = false;
  KeyLayer layer_ = KeyLayer::Letters;
  KeyboardPurpose purpose_ = KeyboardPurpose::Text;
  float keyHeight_ = 44;
  foundation::Source repeat_;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit
