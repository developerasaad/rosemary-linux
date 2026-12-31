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

namespace veyrune::screens {

// The panel of the controls used most, over whatever is in front. Each shows the
// state of a system service and asks it to change; none of it is kept here.
class QuickSettings final : public ui::View {
 public:
  struct Actions {
    std::function<void()> close;
    // Opens a Settings screen: "", "wifi" or "bluetooth".
    std::function<void(const std::string&)> settings;
    std::function<void()> lock;
    std::function<void()> power;
  };

  QuickSettings(Context& context, Actions actions, std::unique_ptr<ui::View> notifications);

  // Back to the main controls, as when the drawer opens. While the device is
  // locked, only the controls that need no unlock are shown.
  void reset(bool locked);
  void setDate(std::string date);

  void paint(SkCanvas& canvas, const ui::Appearance& appearance) const override;
  ui::EventResult handle(const ui::TouchEvent& event) override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;

 private:
  enum class Detail { Wifi, Bluetooth };

  void showDetail(Detail detail);
  void refresh();

  Context& context_;
  Actions actions_;
  ui::Panel* sheet_ = nullptr;
  ui::Label* date_ = nullptr;
  ui::GlyphButton* settingsButton_ = nullptr;
  ui::GlyphButton* lockButton_ = nullptr;
  ui::View* notifications_ = nullptr;
  bool restricted_ = false;
  ui::ToggleTile* wifi_ = nullptr;
  ui::ToggleTile* bluetooth_ = nullptr;
  ui::ToggleTile* silent_ = nullptr;
  ui::ToggleTile* dark_ = nullptr;
  ui::Slider* brightness_ = nullptr;
  ui::Slider* volume_ = nullptr;
  ImageSlot wifiIcon_;
  ImageSlot bluetoothIcon_;
  ImageSlot silentIcon_;
  ImageSlot brightnessIcon_;
  ImageSlot volumeIcon_;
  ui::TapRecognizer tap_;
  std::vector<services::Subscription> subscriptions_;
};

}  // namespace veyrune::screens
