// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/QuickSettings/QuickSettings.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Interface/Components/Indicators.h"
#include "Interface/Components/Network/NetworkList.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Services/Mapping.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::screens {
namespace {

// The drawer's corners lie above the top edge of the display, out of sight.
constexpr float kCorner = 24;
// The most of the display the drawer covers; the rest dismisses it on a tap.
constexpr float kMaxFraction = 0.9F;

std::unique_ptr<ui::Button> wide(const std::string& title, std::function<void()> click) {
  auto button = std::make_unique<ui::Button>(title, ui::ButtonStyle::Tonal);
  button->setOnClick(std::move(click));
  return button;
}

}  // namespace

QuickSettings::QuickSettings(Context& context, Actions actions,
                             std::unique_ptr<ui::View> notifications)
    : context_(context), actions_(std::move(actions)) {
  sheet_ =
      &emplace<ui::Panel>(ui::ColorRole::Surface, kCorner, ui::Insets{12, kCorner + 12, 12, 12});
  auto& column = sheet_->emplace<ui::Linear>(ui::Axis::Vertical, 8.0F);

  auto& header = column.emplace<ui::Linear>(ui::Axis::Horizontal, 4.0F, ui::Insets{8, 0, 0, 0});
  date_ = &header.emplace<ui::Label>("", ui::TextRole::Headline);
  date_->setFlex(1);
  date_->setAlign(ui::Align::Stretch, ui::Align::Center);
  settingsButton_ = &header.emplace<ui::GlyphButton>(ui::Glyph::Settings, "Settings");
  settingsButton_->setOnClick([this] {
    const auto open = actions_.settings;
    open("");
  });
  lockButton_ = &header.emplace<ui::GlyphButton>(ui::Glyph::Lock, "Lock");
  lockButton_->setOnClick([this] {
    const auto lock = actions_.lock;
    lock();
  });
  header.emplace<ui::GlyphButton>(ui::Glyph::Power, "Power menu").setOnClick([this] {
    const auto power = actions_.power;
    power();
  });
  header.emplace<ui::GlyphButton>(ui::Glyph::Close, "Close").setOnClick([this] {
    const auto close = actions_.close;
    close();
  });

  auto& scroll = column.emplace<ui::ScrollView>();
  scroll.setFlex(1);
  content_ = &scroll.setContent(std::make_unique<ui::Linear>(ui::Axis::Vertical, 10.0F));
  main_ = &content_->emplace<ui::Linear>(ui::Axis::Vertical, 10.0F);
  detail_ = &content_->emplace<ui::Linear>(ui::Axis::Vertical, 8.0F);
  detail_->setVisible(false);

  auto& tiles = main_->emplace<ui::Grid>(2, 72.0F, 8.0F);
  wifi_ = &tiles.emplace<ui::ToggleTile>("Wi-Fi");
  wifi_->setOnToggle(
      [this](bool on) { context_.network.setWifiEnabled(on, context_.report("Wi-Fi")); });
  wifi_->setOnDetails([this] { showDetail(Detail::Wifi); });
  bluetooth_ = &tiles.emplace<ui::ToggleTile>("Bluetooth");
  bluetooth_->setOnToggle(
      [this](bool on) { context_.bluetooth.setPowered(on, context_.report("Bluetooth")); });
  bluetooth_->setOnDetails([this] { showDetail(Detail::Bluetooth); });
  silent_ = &tiles.emplace<ui::ToggleTile>("Mute");
  silent_->setOnToggle([this](bool on) { context_.audio.setMuted(on, context_.report("Sound")); });
  dark_ = &tiles.emplace<ui::ToggleTile>("Dark theme");
  dark_->setOnToggle([this](bool on) {
    services::PreferenceState state = context_.preferences.state();
    state.dark = on;
    context_.preferences.set(state);
  });

  brightness_ = &main_->emplace<ui::Slider>("Brightness");
  brightness_->setOnChange([this](float value) {
    const int percent =
        std::max(services::kMinimumBrightnessPercent, static_cast<int>(std::lround(value * 100)));
    context_.backlight.setBrightness(percent, context_.report("Brightness"));
  });
  brightness_->setOnRelease([this] { refresh(); });
  volume_ = &main_->emplace<ui::Slider>("Volume");
  volume_->setOnChange([this](float value) {
    context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
  });
  volume_->setOnRelease([this] { refresh(); });

  notifications_ = notifications.get();
  content_->add(std::move(notifications));

  const auto changed = [this] { refresh(); };
  subscriptions_.push_back(context_.network.changed().connect(changed));
  subscriptions_.push_back(context_.bluetooth.changed().connect([this] {
    refresh();
    refreshDevices();
  }));
  subscriptions_.push_back(context_.audio.changed().connect(changed));
  subscriptions_.push_back(context_.backlight.changed().connect(changed));
  subscriptions_.push_back(context_.preferences.changed().connect(changed));
}

void QuickSettings::reset(bool locked) {
  restricted_ = locked;
  settingsButton_->setVisible(!locked);
  lockButton_->setVisible(!locked);
  notifications_->setVisible(!locked);
  showDetail(Detail::None);
  refresh();
}

void QuickSettings::setDate(std::string date) { date_->setText(std::move(date)); }

void QuickSettings::showDetail(Detail detail) {
  if (restricted_ && detail != Detail::None) {
    return;
  }
  shown_ = detail;
  detail_->clearChildren();
  devices_ = nullptr;
  main_->setVisible(detail == Detail::None);
  detail_->setVisible(detail != Detail::None);
  if (detail == Detail::None) {
    requestLayout();
    return;
  }
  auto& title = detail_->emplace<ui::Linear>(ui::Axis::Horizontal, 4.0F);
  title.emplace<ui::GlyphButton>(ui::Glyph::Back, "Back").setOnClick([this] {
    showDetail(Detail::None);
  });
  auto& name = title.emplace<ui::Label>(detail == Detail::Wifi ? "Wi-Fi" : "Bluetooth",
                                        ui::TextRole::Headline);
  name.setFlex(1);
  name.setAlign(ui::Align::Stretch, ui::Align::Center);
  if (detail == Detail::Wifi) {
    detail_->emplace<NetworkList>(context_, NetworkList::Actions{});
    context_.network.scan({});
  } else {
    devices_ = &detail_->emplace<ui::Linear>(ui::Axis::Vertical);
    refreshDevices();
  }
  detail_->add(
      wide(detail == Detail::Wifi ? "Wi-Fi settings" : "Bluetooth settings", [this, detail] {
        const auto open = actions_.settings;
        open(detail == Detail::Wifi ? "wifi" : "bluetooth");
      }));
  requestLayout();
}

void QuickSettings::refreshDevices() {
  if (!devices_) {
    return;
  }
  devices_->clearChildren();
  const auto& state = context_.bluetooth.state();
  bool any = false;
  if (state && state->powered) {
    for (const services::BluetoothDevice& device : state->devices) {
      if (!device.paired) {
        continue;
      }
      any = true;
      auto& row = devices_->emplace<ui::ListRow>(device.name);
      row.setSubtitle(device.connected ? "Connected" : "Paired");
      row.setSelected(device.connected);
      row.setOnClick([this, path = device.path, connected = device.connected] {
        if (connected) {
          context_.bluetooth.disconnect(path, context_.report("Bluetooth"));
        } else {
          context_.bluetooth.connect(path, context_.report("Could not connect"));
        }
      });
    }
  }
  if (!any) {
    devices_->emplace<ui::Label>(
        state && !state->powered ? "Bluetooth is off" : "No paired devices", ui::TextRole::Label,
        ui::ColorRole::TextSecondary);
  }
}

void QuickSettings::refresh() {
  const auto& appearance = this->appearance();
  const auto tint = [&appearance](bool on) {
    return appearance.color(on ? ui::ColorRole::OnAccent : ui::ColorRole::TextPrimary);
  };
  const auto& network = context_.network.state();
  wifi_->setVisible(!network || network->wifiPresent);
  wifi_->setEnabled(network && network->wifiHardwareEnabled);
  wifi_->setChecked(network && network->wifiEnabled);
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
  wifi_->setSubtitle(!network                ? "Unavailable"
                     : !network->wifiEnabled ? "Off"
                     : connected.empty()     ? "Not connected"
                                             : connected);
  context_.images.symbol(wifiIcon_, "status/wifi", signalState(connected.empty() ? 100 : strength),
                         24, tint(wifi_->checked()),
                         [this](sk_sp<SkImage> image) { wifi_->setIcon(std::move(image)); });

  const auto& bluetooth = context_.bluetooth.state();
  bluetooth_->setVisible(bluetooth && bluetooth->adapter);
  if (bluetooth && bluetooth->adapter) {
    bluetooth_->setChecked(bluetooth->powered);
    const auto found = std::find_if(bluetooth->devices.begin(), bluetooth->devices.end(),
                                    [](const auto& device) { return device.connected; });
    bluetooth_->setSubtitle(!bluetooth->powered                 ? "Off"
                            : found != bluetooth->devices.end() ? found->name
                                                                : "On");
    if (const auto indicator = bluetoothIndicator(bluetooth)) {
      context_.images.symbol(
          bluetoothIcon_, indicator->symbol, indicator->state, 24, tint(bluetooth->powered),
          [this](sk_sp<SkImage> image) { bluetooth_->setIcon(std::move(image)); });
    }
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
  dark_->setChecked(context_.preferences.state().dark);

  const auto& brightness = context_.backlight.state();
  brightness_->setVisible(brightness.has_value());
  if (brightness) {
    brightness_->setValue(static_cast<float>(brightness->percent) / 100);
    context_.images.symbol(
        brightnessIcon_, "status/brightness", brightnessState(brightness->percent), 24, tint(false),
        [this](sk_sp<SkImage> image) { brightness_->setIcon(std::move(image)); });
  }
}

void QuickSettings::paint(SkCanvas& canvas, const ui::Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(appearance.color(ui::ColorRole::Scrim));
  canvas.drawRect(localBounds(), paint);
}

ui::EventResult QuickSettings::handle(const ui::TouchEvent& event) {
  if (tap_.handle(event) && !sheet_->bounds().contains(event.position.x(), event.position.y())) {
    const auto close = actions_.close;
    close();
  }
  return ui::EventResult::Handled;
}

void QuickSettings::layoutChildren(const ui::Appearance& appearance) {
  // The drawer spans the display's width and hangs from its top edge. It is as tall as
  // its content, up to most of the display.
  const float width = size().width();
  const SkSize wanted = sheet_->measure({width, size().height() + kCorner}, appearance);
  const float height = std::min(wanted.height(), size().height() * kMaxFraction);
  sheet_->arrange(SkRect::MakeXYWH(0, -kCorner, width, height + kCorner), appearance);
}

}  // namespace veyrune::screens
