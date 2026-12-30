// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The status bar at the top edge and the gesture bar at the bottom edge. Both
// are swipe areas: their touches stay with them while the finger moves away.
#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "Interface/Controls.h"
#include "Interface/Gestures.h"
#include "Interface/View.h"
#include "Shell/Indicators.h"

namespace veyrune::shell {

class StatusBar final : public ui::View {
 public:
  static constexpr float kHeight = 32;
  static constexpr float kIconSize = 18;
  enum Slot { kWifi, kBluetooth, kBattery };

  StatusBar();

  void setTime(std::string time);
  // An indicator without hardware is left out. Its image follows with setImage.
  void setIndicator(Slot slot, const std::optional<Indicator>& indicator);
  void setImage(Slot slot, sk_sp<SkImage> image);

  // A finger that pulls the bar down: how far below the bar it is, and when it
  // is lifted, its velocity downwards.
  void setOnPull(std::function<void(float)> callback) { pulled_ = std::move(callback); }
  void setOnRelease(std::function<void(float)> callback) { released_ = std::move(callback); }

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;

 private:
  static constexpr std::size_t kSlots = 3;

  ui::Label* clock_ = nullptr;
  ui::Label* charge_ = nullptr;
  std::array<ui::Icon*, kSlots> icons_ = {};
  ui::DragRecognizer drag_{ui::Axis::Vertical, 4, 1};
  bool pulling_ = false;
  std::function<void(float)> pulled_;
  std::function<void(float)> released_;
};

// Swiped up from: lifted, it goes home; held still, it opens the switcher.
class GestureBar final : public ui::View {
 public:
  static constexpr float kHeight = 24;

  void setOnHome(std::function<void()> callback) { home_ = std::move(callback); }
  void setOnSwitcher(std::function<void()> callback) { switcher_ = std::move(callback); }

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;
  ui::Semantics semantics() const override {
    return {.role = ui::Role::Image, .label = "Swipe up to go home, hold for open applications"};
  }

 private:
  void report(ui::EdgeSwipe swipe);

  ui::EdgeSwipeRecognizer swipe_{{.edgeTop = 0}};
  foundation::Source holdTimer_;
  std::function<void()> home_;
  std::function<void()> switcher_;
};

}  // namespace veyrune::shell
