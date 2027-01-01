// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/QuickSettings/QuickSettings.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Indicators.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/QuickSettings/NetworkContent.h"
#include "Interface/Components/QuickSettings/Tile.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/Slider.h"
#include "Interface/Components/SymbolButton.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Mapping.h"

namespace veyrune::interface {
namespace {

// Between the controls of the shade.
constexpr float kSpacing = 10;

}  // namespace

QuickSettings::QuickSettings(Context& context, services::Flashlight& flashlight, Actions actions)
    : context_(context), flashlight_(flashlight), actions_(std::move(actions)) {
  column_ = &emplace<toolkit::Linear>(toolkit::Axis::Vertical, 8.0F);
  auto& column = *column_;
  auto& header =
      column.emplace<toolkit::Linear>(toolkit::Axis::Horizontal, 4.0F, toolkit::Insets{8, 0, 0, 0});
  date_ = &header.emplace<toolkit::Label>("", toolkit::TextRole::Headline);
  date_->setFlex(1);
  date_->setAlign(toolkit::Align::Stretch, toolkit::Align::Center);
  settingsButton_ =
      &header.emplace<toolkit::SymbolButton>(context_.images, "action/settings", "Settings");
  settingsButton_->setOnClick([this] {
    const auto open = actions_.settings;
    open("");
  });
  lockButton_ = &header.emplace<toolkit::SymbolButton>(context_.images, "action/lock", "Lock");
  lockButton_->setOnClick([this] {
    const auto lock = actions_.lock;
    lock();
  });
  header.emplace<toolkit::SymbolButton>(context_.images, "action/power", "Power menu")
      .setOnClick([this] {
        const auto power = actions_.power;
        power();
      });

  scroll_ = &column.emplace<toolkit::ScrollView>();
  scroll_->setFlex(1);
  auto& content =
      scroll_->setContent(std::make_unique<toolkit::Linear>(toolkit::Axis::Vertical, kSpacing));

  auto& tiles = content.emplace<toolkit::Grid>(2, toolkit::Metrics{}.tileHeight, 8.0F);
  tiles_ = &tiles;
  wifi_ = &tiles.emplace<toolkit::ToggleTile>("Wi-Fi");
  wifi_->setOnToggle(
      [this](bool on) { context_.network.setWifiEnabled(on, context_.report("Wi-Fi")); });
  wifi_->setOnDetails([this] { showDetail(Detail::Wifi); });
  bluetooth_ = &tiles.emplace<toolkit::ToggleTile>("Bluetooth");
  bluetooth_->setOnToggle(
      [this](bool on) { context_.bluetooth.setPowered(on, context_.report("Bluetooth")); });
  bluetooth_->setOnDetails([this] { showDetail(Detail::Bluetooth); });
  torch_ = &tiles.emplace<toolkit::ToggleTile>("Flashlight");
  torch_->setOnToggle([this](bool) { flashlight_.toggle(context_.report("Flashlight")); });
  silent_ = &tiles.emplace<toolkit::ToggleTile>("Mute");
  silent_->setOnToggle([this](bool on) { context_.audio.setMuted(on, context_.report("Sound")); });
  dark_ = &tiles.emplace<toolkit::ToggleTile>("Dark theme");
  dark_->setOnToggle(
      [this](bool on) { context_.theme.setDark(on, context_.report("Appearance")); });

  sliders_ = &content.emplace<toolkit::Linear>(toolkit::Axis::Vertical, kSpacing);
  brightness_ = &sliders_->emplace<toolkit::Slider>("Brightness");
  brightness_->setOnChange([this](float value) {
    const int percent =
        std::max(services::kMinimumBrightnessPercent, static_cast<int>(std::lround(value * 100)));
    context_.backlight.setBrightness(percent, context_.report("Brightness"));
  });
  brightness_->setOnRelease([this] { refresh(); });
  volume_ = &sliders_->emplace<toolkit::Slider>("Volume");
  volume_->setOnChange([this](float value) {
    context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
  });
  volume_->setOnRelease([this] { refresh(); });

  const auto changed = [this] { refresh(); };
  subscriptions_.push_back(context_.network.changed().connect(changed));
  subscriptions_.push_back(context_.bluetooth.changed().connect(changed));
  subscriptions_.push_back(context_.audio.changed().connect(changed));
  subscriptions_.push_back(context_.backlight.changed().connect(changed));
  subscriptions_.push_back(context_.theme.changed().connect(changed));
  subscriptions_.push_back(flashlight_.changed().connect(changed));
}

void QuickSettings::setLocked(bool locked) {
  restricted_ = locked;
  settingsButton_->setVisible(!locked);
  lockButton_->setVisible(!locked);
  refresh();
}

void QuickSettings::appear() {
  flashlight_.refresh();
  refresh();
}

float QuickSettings::dragLimit() const {
  // Drags on the controls move the shade; a list that scrolls keeps its own.
  return scroll_->maxScrollOffset() > 0
             ? tiles_->originInSurface().y() + tiles_->size().height() - originInSurface().y()
             : size().height();
}

bool QuickSettings::listAtEnd() const {
  return scroll_->scrollOffset() >= scroll_->maxScrollOffset() - 0.5F;
}

void QuickSettings::setDate(std::string date) { date_->setText(std::move(date)); }

void QuickSettings::showDetail(Detail detail) {
  if (restricted_) {
    return;
  }
  const bool wifi = detail == Detail::Wifi;
  context_.dialogs.show(
      {.title = wifi ? "Wi-Fi" : "Bluetooth",
       .control = [&context = context_,
                   wifi] { return wifi ? wifiSwitch(context) : bluetoothSwitch(context); },
       .content = [&context = context_,
                   wifi] { return wifi ? wifiContent(context) : bluetoothContent(context); },
       .accept = "Settings",
       .reject = "Done",
       .accepted = [open = actions_.settings,
                    wifi](const auto&) { open(wifi ? "wifi" : "bluetooth"); },
       .key = wifi ? "wifi" : "bluetooth",
       // Out of the tile, and back into it while the shade shows it.
       .origin = [this, wifi]() -> std::optional<toolkit::DialogOrigin> {
         toolkit::ToggleTile* tile = wifi ? wifi_ : bluetooth_;
         if (!shown_ || !shown_() || !tile->visible()) {
           return std::nullopt;
         }
         return toolkit::DialogOrigin{
             .view = tile,
             .radius = appearance().metrics.radiusMedium,
             .color = appearance().color(tile->checked() ? toolkit::ColorRole::Accent
                                                         : toolkit::ColorRole::SurfaceRaised)};
       },
       // Networks and devices arrive after it has opened.
       .fill = true});
}

void QuickSettings::refresh() {
  const auto& appearance = this->appearance();
  const auto tint = [&appearance](bool on) {
    return appearance.color(on ? toolkit::ColorRole::OnAccent : toolkit::ColorRole::TextPrimary);
  };
  const auto& network = context_.network.state();
  wifi_->setVisible(!network || network->wifiPresent);
  wifi_->setEnabled(network && network->wifiHardwareEnabled);
  const bool wifiOn = network && network->wifiRequested.value_or(network->wifiEnabled);
  wifi_->setChecked(wifiOn);
  std::string connected;
  int strength = 0;
  if (network) {
    for (const auto& each : network->networks) {
      if (each.active) {
        connected = each.name;
        strength = each.strength;
      }
    }
  }
  wifi_->setSubtitle(!network                             ? "Unavailable"
                     : network->wifiRequested.has_value() ? (wifiOn ? "Turning on" : "Turning off")
                     : !network->wifiEnabled              ? "Off"
                     : connected.empty()                  ? "Not connected"
                                                          : connected);
  context_.images.symbol(wifiIcon_, "status/wifi", signalState(connected.empty() ? 100 : strength),
                         24, tint(wifi_->checked()),
                         [this](sk_sp<SkImage> image) { wifi_->setIcon(std::move(image)); });

  const auto& bluetooth = context_.bluetooth.state();
  bluetooth_->setVisible(bluetooth && bluetooth->adapter);
  if (bluetooth && bluetooth->adapter) {
    const bool on = bluetooth->requestedPower.value_or(bluetooth->powered);
    bluetooth_->setChecked(on);
    const auto found = std::find_if(bluetooth->devices.begin(), bluetooth->devices.end(),
                                    [](const auto& device) { return device.connected; });
    bluetooth_->setSubtitle(bluetooth->requestedPower.has_value()
                                ? (on ? "Turning on" : "Turning off")
                            : !bluetooth->powered               ? "Off"
                            : found != bluetooth->devices.end() ? found->name
                                                                : "On");
    if (const auto indicator = bluetoothIndicator(bluetooth)) {
      context_.images.symbol(
          bluetoothIcon_, indicator->symbol, indicator->state, 24, tint(on),
          [this](sk_sp<SkImage> image) { bluetooth_->setIcon(std::move(image)); });
    }
  }

  const auto& torch = flashlight_.state();
  torch_->setVisible(torch.has_value());
  torch_->setChecked(torch && torch->on);
  torch_->setSubtitle(torch && torch->on ? "On" : "Off");
  if (torch) {
    context_.images.symbol(torchIcon_, "status/flashlight", "", 24, tint(torch->on),
                           [this](sk_sp<SkImage> image) { torch_->setIcon(std::move(image)); });
  }

  const auto& volume = context_.audio.state();
  silent_->setVisible(volume.has_value());
  volume_->setVisible(volume.has_value());
  if (volume) {
    silent_->setChecked(volume->muted);
    volume_->setValue(static_cast<float>(volume->level));
    context_.images.symbol(silentIcon_, "status/volume", "muted", 24, tint(volume->muted),
                           [this](sk_sp<SkImage> image) { silent_->setIcon(std::move(image)); });
    context_.images.symbol(volumeIcon_, "status/volume", volumeState(volume), 24, tint(false),
                           [this](sk_sp<SkImage> image) { volume_->setIcon(std::move(image)); });
  }
  dark_->setChecked(context_.theme.dark());

  const auto& brightness = context_.backlight.state();
  brightness_->setVisible(brightness.has_value());
  if (brightness) {
    brightness_->setValue(static_cast<float>(brightness->percent) / 100);
    context_.images.symbol(
        brightnessIcon_, "status/brightness", brightnessState(brightness->percent), 24, tint(false),
        [this](sk_sp<SkImage> image) { brightness_->setIcon(std::move(image)); });
  }
}

void QuickSettings::layoutChildren(const toolkit::Appearance& appearance) {
  column_->measure({size().width(), size().height()}, appearance);
  column_->arrange(localBounds(), appearance);
}

}  // namespace veyrune::interface
