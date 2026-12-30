// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>

#include "Interface/Toolkit/View.h"
#include "Interface/Components/Widgets.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Presentation/Context.h"
#include "Interface/Components/Indicators.h"

namespace veyrune::screens {

// The time and the state of Wi-Fi, Bluetooth, sound and the battery. With an
// application or screen in front it also has its title and the close control.
class StatusBar final : public ui::View {
 public:
  static constexpr float kHeight = 44;

  explicit StatusBar(Context& context);

  void setTime(std::string time);
  // A title shows the close control; empty leaves the time at the start.
  void setForeground(std::string title, bool keyboardControl);
  void setSolid(bool solid);
  // A tap on the bar, to open QuickSettings.
  void setOnOpen(std::function<void()> callback) { opened_ = std::move(callback); }
  void setOnClose(std::function<void()> callback) { closed_ = std::move(callback); }
  void setOnKeyboard(std::function<void()> callback) { keyboard_ = std::move(callback); }
  // Redraws the indicators from the services.
  void refresh();

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;
  ui::Semantics semantics() const override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  struct Shown {
    ImageSlot slot;
    sk_sp<SkImage> image;
    std::string label;
  };

  Context& context_;
  ui::GlyphButton* close_ = nullptr;
  ui::GlyphButton* keyboardButton_ = nullptr;
  std::string time_;
  std::string title_;
  std::string battery_;
  bool solid_ = false;
  std::array<Shown, 4> indicators_;
  std::array<bool, 4> present_{};
  std::function<void()> opened_;
  std::function<void()> closed_;
  std::function<void()> keyboard_;
  ui::TapRecognizer tap_;
  std::array<services::Subscription, 4> subscriptions_;
  mutable ui::TextBlock timeBlock_;
  mutable ui::TextBlock titleBlock_;
  mutable ui::TextBlock batteryBlock_;
};

}  // namespace veyrune::screens
