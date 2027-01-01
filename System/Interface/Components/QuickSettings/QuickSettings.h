// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Slider.h"
#include "Interface/Components/SymbolButton.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"
#include "Services/Flashlight/Flashlight.h"

namespace veyrune::interface {

// The system controls of the shade: the date, tiles and sliders. Each shows the
// state of a system service and asks it to change; none of it is kept here.
class QuickSettings final : public toolkit::View {
 public:
  struct Actions {
    // Opens a Settings screen: "", "wifi" or "bluetooth".
    std::function<void(const std::string&)> settings;
    std::function<void()> lock;
    std::function<void()> power;
  };

  QuickSettings(Context& context, services::Flashlight& flashlight, Actions actions);

  // While the device is locked, only the controls that need no unlock are shown.
  void setLocked(bool locked);
  void setDate(std::string date);
  // The panel is about to show: state that no service announces is read again.
  void appear();
  // Whether the controls are on screen, for dialogs that return to a tile.
  void setShownWhen(std::function<bool()> shown) { shown_ = std::move(shown); }
  // Drags that start above this, in the panel, move the shade; below, they
  // scroll the controls.
  float dragLimit() const;
  // Whether the controls can scroll no further down.
  bool listAtEnd() const;

  // Its images are tinted for the appearance, whatever refreshed first.
  void appearanceChanged() override { refresh(); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  enum class Detail { Wifi, Bluetooth };

  void showDetail(Detail detail);
  void refresh();

  Context& context_;
  services::Flashlight& flashlight_;
  Actions actions_;
  std::function<bool()> shown_;

  toolkit::Linear* column_ = nullptr;
  toolkit::Label* date_ = nullptr;
  toolkit::SymbolButton* settingsButton_ = nullptr;
  toolkit::SymbolButton* lockButton_ = nullptr;
  toolkit::ScrollView* scroll_ = nullptr;
  toolkit::View* tiles_ = nullptr;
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
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::interface
