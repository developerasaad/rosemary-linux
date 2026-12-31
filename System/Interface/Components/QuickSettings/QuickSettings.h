// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Slider.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The panel of the controls used most, over whatever is in front. Each shows the
// state of a system service and asks it to change; none of it is kept here.
class QuickSettings final : public toolkit::View {
 public:
  struct Actions {
    std::function<void()> close;
    // Opens a Settings screen: "", "wifi" or "bluetooth".
    std::function<void(const std::string&)> settings;
    std::function<void()> lock;
    std::function<void()> power;
  };

  QuickSettings(Context& context, Actions actions, std::unique_ptr<toolkit::View> notifications);

  // Back to the main controls, as when the drawer opens. While the device is
  // locked, only the controls that need no unlock are shown.
  void reset(bool locked);
  void setDate(std::string date);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  enum class Detail { Wifi, Bluetooth };

  void showDetail(Detail detail);
  void refresh();

  Context& context_;
  Actions actions_;
  toolkit::Panel* sheet_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::GlyphButton* settingsButton_ = nullptr;
  toolkit::GlyphButton* lockButton_ = nullptr;
  toolkit::View* notifications_ = nullptr;
  bool restricted_ = false;
  toolkit::ToggleTile* wifi_ = nullptr;
  toolkit::ToggleTile* bluetooth_ = nullptr;
  toolkit::ToggleTile* silent_ = nullptr;
  toolkit::ToggleTile* dark_ = nullptr;
  toolkit::Slider* brightness_ = nullptr;
  toolkit::Slider* volume_ = nullptr;
  ImageSlot wifiIcon_;
  ImageSlot bluetoothIcon_;
  ImageSlot silentIcon_;
  ImageSlot brightnessIcon_;
  ImageSlot volumeIcon_;
  toolkit::TapRecognizer tap_;
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::interface
