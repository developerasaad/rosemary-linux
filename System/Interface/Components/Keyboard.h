// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

// The on-screen keyboard, for the built-in screens and for applications. It
// types every printable ASCII character.
//
// Ten keys share the width, so on a phone a letter key is narrower than the other
// touch targets; it is taller instead, and the keys have no gaps between their
// touch areas.
class Keyboard : public View {
 public:
  enum class Action { Type, Shift, Backspace, Space, Return, Letters, Symbols, MoreSymbols };
  enum class Shift { Off, Once, Locked };

  struct Key {
    Action action;
    std::string label;  // the text that a Type key types
    SkRect area;        // where it can be touched
    SkRect cap;         // where it is drawn
  };

  // The events a key stands for, as a hardware keyboard would send them.
  explicit Keyboard(std::function<void(const KeyEvent&)> onKey) : typed_(std::move(onKey)) {}

  const std::vector<Key>& keys() const { return keys_; }
  Shift shift() const { return shift_; }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  Semantics semantics() const override { return {.role = Role::Keyboard, .label = "Keyboard"}; }
  void collectSemantics(std::vector<SemanticNode>& nodes, SkPoint origin) const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void layoutChildren(const Appearance& appearance) override;

 private:
  enum class KeyLayer { Letters, Symbols, MoreSymbols };
  // A finger that is on a key.
  struct Press {
    int id;
    int key;
    bool done;  // the key already acted
  };

  void rebuild();
  int keyAt(SkPoint point) const;
  std::string name(const Key& key) const;
  void activate(const Key& key, std::vector<KeyEvent>& events);
  void showLayer(KeyLayer layer);
  void repeatBackspace(std::chrono::milliseconds delay);
  void send(const std::vector<KeyEvent>& events) const;

  std::function<void(const KeyEvent&)> typed_;
  std::vector<Key> keys_;
  std::vector<Press> presses_;
  KeyLayer layer_ = KeyLayer::Letters;
  Shift shift_ = Shift::Off;
  float keyHeight_ = 52;
  foundation::Source repeat_;
  mutable TextBlock block_;
};

}  // namespace veyrune::toolkit
