// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// What the field being typed into holds, which decides the keys around the space
// bar and what Enter shows.
enum class KeyboardPurpose { Text, Password, Email, Url };

// The on-screen keyboard, for the built-in screens and for applications: a row of
// numbers above letters or symbols. It types every printable ASCII character.
//
// Ten keys share the width, so on a phone a letter key is narrower than the other
// touch targets; it is as tall as them instead, the keys have no gaps between
// their touch areas, and the outer ones reach the edges.
class Keyboard : public View {
 public:
  enum class Action { Type, Shift, Backspace, Space, Return, Letters, Symbols };
  // Once: the next letter only. Locked: every letter until Shift is tapped.
  enum class Shift { Off, Once, Locked };

  static constexpr int kRows = 5;
  static constexpr float kPadding = 6;
  static constexpr float height(float keyHeight) { return kRows * keyHeight + 2 * kPadding; }

  struct Key {
    Action action;
    std::string label;  // the text that a Type key types
    SkRect area;        // where it can be touched
    SkRect cap;         // where it is drawn
  };

  // The events a key stands for, as a hardware keyboard would send them.
  explicit Keyboard(std::function<void(const KeyEvent&)> onKey) : typed_(std::move(onKey)) {}

  // Also starts again on the letters, without Shift.
  void setPurpose(KeyboardPurpose purpose);
  // Lets go of every key, as when the keyboard leaves the screen under a finger.
  void reset();

  const std::vector<Key>& keys() const { return keys_; }
  Shift shift() const { return shift_; }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  bool onFrame(Time now) override;
  Semantics semantics() const override { return {.role = Role::Keyboard, .label = "Keyboard"}; }
  void collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  enum class KeyLayer { Letters, Symbols };

  // A finger that is on a key.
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

  void rebuild();
  int keyAt(SkPoint point) const;
  std::string name(const Key& key) const;
  void activate(const Key& key, std::vector<KeyEvent>& events);
  void pressShift(int finger, std::chrono::milliseconds time);
  void releaseShift();
  void showLayer(KeyLayer layer);
  void release(int key);
  void repeatBackspace(std::chrono::milliseconds delay);
  void send(const std::vector<KeyEvent>& events) const;

  std::function<void(const KeyEvent&)> typed_;
  std::vector<Key> keys_;
  std::vector<Press> presses_;
  std::vector<Glow> glows_;
  KeyLayer layer_ = KeyLayer::Letters;
  KeyboardPurpose purpose_ = KeyboardPurpose::Text;
  Shift shift_ = Shift::Off;
  std::optional<int> shiftFinger_;                        // on Shift
  bool shiftUsed_ = false;                                // letters were typed while it was held
  std::optional<std::chrono::milliseconds> shiftTapped_;  // on the touch clock
  float keyHeight_ = 44;
  foundation::Source repeat_;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit
