// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Controls.h"
#include "Interface/Scrolling.h"

namespace veyrune::shell {

// A Wi-Fi network in the list.
struct NetworkRow {
  std::string ssid = {};  // identifies the network
  std::string name = {};  // what is shown
  std::string subtitle = {};
  std::string signal = {};  // the state of status/wifi: low, medium or full
  bool secured = false;
  bool active = false;
  bool operator==(const NetworkRow&) const = default;
};

// The state of a toggle that is shown.
struct Toggle {
  bool on = false;
  std::string subtitle = {};
  bool enabled = true;
  bool operator==(const Toggle&) const = default;
};

// The quick controls, pulled down from the status bar over a scrim. A swipe up
// or a tap beside the panel closes it. It shows the state it is given and asks
// its owner for changes.
class ControlCenter final : public ui::DragView {
 public:
  enum ToggleId { kWifi, kBluetooth, kKeyboard };
  enum SliderId { kBrightness, kVolume };
  enum ActionId { kLock, kRestart, kPowerOff };
  struct NetworkIcons {
    sk_sp<SkImage> low;
    sk_sp<SkImage> medium;
    sk_sp<SkImage> full;
    sk_sp<SkImage> secured;
  };

  // What is left below the panel to tap, so that it closes.
  static constexpr float kBelow = 64;

  ControlCenter();

  // Follows a finger to this distance from the top of the view.
  void pull(float edge);
  // The finger was lifted, moving down at velocity: opens or closes.
  void settle(float velocity);
  void open();
  void close();
  // Closed at once, without telling.
  void reset();
  // How far the panel is out, in logical pixels.
  float revealed() const { return position_.value(); }
  // Called once the panel has gone.
  void setOnClosed(std::function<void()> callback) { closed_ = std::move(callback); }

  // Empty to leave the toggle out.
  void setToggle(ToggleId id, const std::optional<Toggle>& toggle);
  void setToggleIcon(ToggleId id, sk_sp<SkImage> icon);
  // From 0 to 1; empty to leave the slider out, disabled when unavailable.
  void setSlider(SliderId id, std::optional<float> value, bool enabled);
  void setSliderIcon(SliderId id, sk_sp<SkImage> icon);
  // The list, or a note in its place; hidden without Wi-Fi.
  void setNetworks(std::vector<NetworkRow> networks, const std::string& note, bool shown);
  void setNetworkIcons(NetworkIcons icons);
  void setActionEnabled(ActionId id, bool enabled);
  void setActionIcon(ActionId id, sk_sp<SkImage> icon);
  // A failure; empty to remove it.
  void showMessage(std::string message);
  const std::string& message() const { return message_->text(); }

  // The user asks for another state.
  void setOnToggle(std::function<void(ToggleId, bool)> callback) {
    toggled_ = std::move(callback);
  }
  void setOnSlide(std::function<void(SliderId, float)> callback) { slid_ = std::move(callback); }
  // A slider was let go: it should show the actual value again.
  void setOnSlideEnd(std::function<void()> callback) { slideEnded_ = std::move(callback); }
  void setOnNetwork(std::function<void(const std::string&)> callback) {
    network_ = std::move(callback);
  }
  void setOnAction(std::function<void(ActionId)> callback) { action_ = std::move(callback); }

  ui::ToggleTile& toggle(ToggleId id) { return *toggles_.at(id); }
  ui::Slider& slider(SliderId id) { return *sliders_.at(id); }
  ui::Button& action(ActionId id) { return *actions_.at(id); }
  // The row of a network, or null.
  ui::ListRow* networkRow(const std::string& ssid) const;
  ui::List& list() { return *list_; }

  bool intercept(const ui::TouchEvent& event) override;

 protected:
  void layoutChildren(const ui::Appearance& appearance) override;
  void dragStarted() override { start_ = position_.value(); }
  void dragged(float translation) override;
  void released(float velocity) override { settle(velocity); }
  void apply() override;
  void arrived() override;

 private:
  float height() const { return panel_ ? panel_->size().height() : 0; }
  void rebuildNetworks();
  void fillRow(ui::ListRow& row, const NetworkRow& network) const;

  ui::Panel* scrim_ = nullptr;
  ui::Panel* panel_ = nullptr;
  std::array<ui::ToggleTile*, 3> toggles_ = {};
  std::array<ui::Slider*, 2> sliders_ = {};
  std::array<ui::Button*, 3> actions_ = {};
  ui::Label* heading_ = nullptr;
  ui::List* list_ = nullptr;
  ui::Label* note_ = nullptr;
  ui::Label* message_ = nullptr;
  std::vector<NetworkRow> networks_;
  std::map<std::string, ui::ListRow*> rows_;  // by ssid
  NetworkIcons networkIcons_;
  float start_ = 0;
  bool opening_ = false;  // where the panel is heading or rests
  // A release that waits for the panel's height.
  std::optional<float> pending_;
  std::optional<int> listTouch_;
  foundation::Source closeTask_;
  std::function<void()> closed_;
  std::function<void(ToggleId, bool)> toggled_;
  std::function<void(SliderId, float)> slid_;
  std::function<void()> slideEnded_;
  std::function<void(const std::string&)> network_;
  std::function<void(ActionId)> action_;
};

}  // namespace veyrune::shell
