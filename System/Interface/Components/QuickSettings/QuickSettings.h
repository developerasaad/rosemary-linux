// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Slider.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Flashlight/Flashlight.h"

namespace veyrune::interface {

class Drawer;
class Reveal;

// The notification shade and quick settings, pulled down from the status bar as on
// Android: first the quick tiles with the notifications, then, pulled further,
// all controls. Each shows the state of a system service and asks it to change;
// none of it is kept here.
class QuickSettings final : public toolkit::View {
 public:
  // How far the shade is pulled: closed, the tiles and notifications, everything.
  static constexpr float kClosed = 0;
  static constexpr float kShade = 1;
  static constexpr float kExpanded = 2;

  struct Actions {
    // Opens a Settings screen: "", "wifi" or "bluetooth".
    std::function<void(const std::string&)> settings;
    std::function<void()> lock;
    std::function<void()> power;
  };

  QuickSettings(Context& context, services::Flashlight& flashlight, Actions actions,
                std::unique_ptr<toolkit::View> notifications);

  // The status indicators, at the top of the sheet.
  void setStatus(std::unique_ptr<toolkit::View> status);
  // While the device is locked, only the controls that need no unlock are shown.
  void setLocked(bool locked);
  float expansion() const { return progress_.value(); }
  // How far the backdrop behind the shade is dimmed and blurred, from 0 to 1.
  float backdrop() const { return std::clamp(progress_.value(), 0.0F, 1.0F); }
  // Shown, or on the way to being shown.
  bool open() const { return progress_.target() > kClosed; }
  // velocity, in stages a second, is where the finger left off.
  void settle(float stage, bool animated = true, float velocity = 0);
  // A finger pulls from the status bar: translation downwards since it began,
  // and its velocity as it lifts.
  void beginPull();
  void pull(float translation);
  void endPull(float velocity);
  // Called when the shade appears or leaves the screen, and when it starts to
  // open or close.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }
  void setDate(std::string date);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool intercept(const toolkit::TouchEvent& event) override;
  bool onFrame(toolkit::Time now) override;
  // Its images are tinted for the appearance, whatever refreshed first.
  void appearanceChanged() override { refresh(); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  enum class Detail { Wifi, Bluetooth };

  void showDetail(Detail detail);
  void refresh();
  // Makes the sheet part of the screen, and takes it off once it is pulled away.
  void appear();
  // Watches a finger that may pull the shade.
  void follow(const toolkit::TouchEvent& event);
  void vanishIfClosed();
  // Where a pull from pullStart_ by the finger's translation puts the shade.
  float valueFor(float translation) const;

  Context& context_;
  services::Flashlight& flashlight_;
  Actions actions_;
  Drawer* drawer_ = nullptr;
  toolkit::Panel* sheet_ = nullptr;
  toolkit::View* status_ = nullptr;
  toolkit::View* tiles_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::GlyphButton* settingsButton_ = nullptr;
  toolkit::GlyphButton* lockButton_ = nullptr;
  toolkit::View* notifications_ = nullptr;
  Reveal* reveal_ = nullptr;
  toolkit::Linear* sliders_ = nullptr;
  bool restricted_ = false;
  toolkit::ToggleTile* wifi_ = nullptr;
  toolkit::ToggleTile* bluetooth_ = nullptr;
  toolkit::ToggleTile* torch_ = nullptr;
  toolkit::ToggleTile* silent_ = nullptr;
  toolkit::ToggleTile* dark_ = nullptr;
  toolkit::Slider* brightness_ = nullptr;
  toolkit::Slider* volume_ = nullptr;
  ImageSlot wifiIcon_;
  ImageSlot bluetoothIcon_;
  ImageSlot torchIcon_;
  ImageSlot silentIcon_;
  ImageSlot brightnessIcon_;
  ImageSlot volumeIcon_;
  toolkit::TapRecognizer tap_;
  toolkit::DragRecognizer drag_{toolkit::Axis::Vertical, 10};
  toolkit::Animator progress_{kClosed, 0.002F};
  float pullStart_ = 0;
  std::optional<float> pulled_;  // the finger's translation, while it pulls
  float slidersHeight_ = 0;
  std::function<void()> changed_;
  void notify();
  // Places the sheet and the sliders for the current expansion.
  void apply();
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::interface
