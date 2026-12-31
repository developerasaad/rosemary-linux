// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <functional>
#include <string>

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The status of the device, the same on every screen. The left side holds the time
// and a mark for pending notifications; the right side holds connectivity, sound and
// the battery. A tap on the bar opens QuickSettings. It holds no application state:
// titles and application controls belong to the application header.
class StatusBar final : public toolkit::View {
 public:
  static constexpr float kHeight = 44;

  explicit StatusBar(Context& context);

  void setTime(std::string time);
  void setNotifications(bool pending);
  // The part of the display that the bar leaves free, in logical pixels: a camera
  // opening, for example. Empty when the display has none.
  void setOpening(SkIRect opening);
  // A tap on the bar, to open QuickSettings.
  void setOnOpen(std::function<void()> callback) { opened_ = std::move(callback); }
  // Redraws the indicators from the services.
  void refresh();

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
  std::function<void()> opened_;
  toolkit::TapRecognizer tap_;
  std::array<services::Subscription, 4> subscriptions_;
  mutable toolkit::TextBlock timeBlock_;
  mutable toolkit::TextBlock batteryBlock_;
};

}  // namespace veyrune::interface
