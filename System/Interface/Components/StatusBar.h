// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <functional>
#include <string>

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Theme/Appearance.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The status of the device, the same on every screen. The left side holds the time
// and a mark for pending notifications; the right side holds connectivity, sound and
// the battery. As on Android, a tap does nothing: the shade is pulled down from
// it. It holds no application state.
class StatusBar final : public toolkit::View {
 public:
  // Above the camera opening, which reaches 34 logical pixels down.
  static constexpr float kHeight = 38;

  explicit StatusBar(Context& context);

  void setTime(std::string time);
  void setNotifications(bool pending);
  // The part of the display that the bar leaves free, in logical pixels: a camera
  // opening, for example. Empty when the display has none.
  void setOpening(SkIRect opening);
  // What it is drawn over, for its contrast.
  void setTone(toolkit::BarTone tone);
  // A pull downwards from the bar: it begins, moves, and ends with the finger's
  // velocity. left says on which side of the opening, or of the middle, it began.
  struct Pull {
    std::function<void(bool left)> begin;
    std::function<void(float translation)> move;
    std::function<void(float velocity)> end;
  };
  void setOnPull(Pull pull) { pull_ = std::move(pull); }
  // Redraws the indicators from the services.
  void refresh();
  // Their images are tinted for the appearance.
  void appearanceChanged() override { refresh(); }

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  toolkit::Semantics semantics() const override;

 private:
  struct Shown {
    ImageSlot slot;
    sk_sp<SkImage> image;
    std::string label;
  };

  Context& context_;
  std::string time_;
  bool notifications_ = false;
  SkIRect opening_ = SkIRect::MakeEmpty();
  std::string battery_;
  std::array<Shown, 4> indicators_;
  std::array<bool, 4> present_{};
  Pull pull_;
  toolkit::BarTone tone_ = toolkit::BarTone::Appearance;
  float pressedAt_ = 0;  // across, where the finger that may pull went down
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 6, 1};
  std::array<services::Subscription, 4> subscriptions_;
  mutable toolkit::TextBlock timeBlock_;
  mutable toolkit::TextBlock batteryBlock_;
};

}  // namespace veyrune::interface
