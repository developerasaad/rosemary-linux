// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Bluetooth, display, sound, notifications and battery.
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "Applications/Settings/Settings.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Notifications/NotificationList.h"
#include "Interface/Components/Progress.h"
#include "Interface/Components/Slider.h"
#include "Interface/Toolkit/Theme/Wallpaper.h"
#include "Services/Configuration/SystemInfo.h"
#include "Services/Mapping.h"

namespace veyrune::interface {
namespace {

std::string fixed(double value, const char* unit) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f %s", value, unit);
  return text;
}

Settings::Factory deviceScreen(std::string path);
Settings::Factory pairScreen();

class BluetoothScreen final : public SettingsScreen {
 public:
  explicit BluetoothScreen(Settings& settings) : SettingsScreen(settings, "Bluetooth") {
    watch(context_.bluetooth.changed());
  }

  bool loaded() const override { return context_.bluetooth.settled(); }
  void populate() override {
    const auto& bluetooth = context_.bluetooth.state();
    if (!bluetooth || !bluetooth->adapter) {
      state("No Bluetooth adapter is available");
      return;
    }
    toggle("Bluetooth", bluetooth->requestedPower.value_or(bluetooth->powered),
           [this](bool on) { context_.bluetooth.setPowered(on, context_.report("Bluetooth")); });
    if (!bluetooth->powered) {
      note(bluetooth->requestedPower.value_or(false) ? "Turning on Bluetooth."
                                                     : "Turn on Bluetooth to connect devices.");
      return;
    }
    caption("Paired devices");
    for (const services::BluetoothDevice& device : bluetooth->devices) {
      if (device.paired) {
        link(device.name, device.connected ? "Connected" : "Not connected",
             [this, path = device.path] { settings_.push(deviceScreen(path)); });
      }
    }
    link("Pair new device", {}, [this] { settings_.push(pairScreen()); });
  }
};

class PairScreen final : public SettingsScreen {
 public:
  explicit PairScreen(Settings& settings) : SettingsScreen(settings, "Pair new device") {
    watch(context_.bluetooth.changed());
    context_.bluetooth.setDiscovering(true, context_.report("Search failed"));
    top().emplace<toolkit::ProgressBar>();
  }
  ~PairScreen() override { context_.bluetooth.setDiscovering(false, {}); }

  bool loaded() const override { return context_.bluetooth.settled(); }
  void populate() override {
    const auto& bluetooth = context_.bluetooth.state();
    if (!bluetooth) {
      return;
    }
    bool found = false;
    for (const services::BluetoothDevice& device : bluetooth->devices) {
      if (device.paired) {
        continue;
      }
      found = true;
      auto& shown = row(device.name, device.address);
      shown.setOnClick([this, path = device.path, name = device.name] {
        context_.message("Pairing with " + name + "\u2026");
        context_.bluetooth.pair(path, context_.report("Could not pair with " + name));
      });
    }
    if (found) {
      note("Choose a device to pair with it.");
    } else {
      state("Searching. Make the other device visible.");
    }
  }
};

class DeviceScreen final : public SettingsScreen {
 public:
  DeviceScreen(Settings& settings, std::string path)
      : SettingsScreen(settings, "Device"), path_(std::move(path)) {
    watch(context_.bluetooth.changed());
  }

  bool loaded() const override { return context_.bluetooth.settled(); }
  void populate() override {
    const auto& bluetooth = context_.bluetooth.state();
    if (!bluetooth) {
      return;
    }
    for (const services::BluetoothDevice& device : bluetooth->devices) {
      if (device.path != path_) {
        continue;
      }
      caption(device.name);
      row("Status", device.connected ? "Connected" : "Not connected");
      row("Address", device.address);
      gap();
      action(device.connected ? "Disconnect" : "Connect", [this, connected = device.connected] {
        if (connected) {
          context_.bluetooth.disconnect(path_, context_.report("Disconnect"));
        } else {
          context_.bluetooth.connect(path_, context_.report("Could not connect"));
        }
      });
      action("Forget device", [this, name = device.name] {
        ask({.title = "Forget " + name + "?", .accept = "Forget", .accepted = [this](const auto&) {
               context_.bluetooth.remove(path_, context_.report("Forget"));
               settings_.pop();
             }});
      });
      return;
    }
    state("The device is gone");
  }

 private:
  std::string path_;
};

constexpr std::array<int, 5> kTimeouts = {30, 60, 120, 300, 600};

std::string timeoutName(int seconds) {
  return seconds < 60    ? std::to_string(seconds) + " seconds"
         : seconds == 60 ? "1 minute"
                         : std::to_string(seconds / 60) + " minutes";
}

class DisplayScreen final : public SettingsScreen {
 public:
  explicit DisplayScreen(Settings& settings) : SettingsScreen(settings, "Display") {
    watch(context_.preferences.changed());
    watch(context_.theme.changed());
    watch(context_.backlight.changed());
  }

  bool loaded() const override { return context_.backlight.settled(); }
  void populate() override {
    slider_ = nullptr;
    if (const auto& brightness = context_.backlight.state()) {
      caption("Brightness");
      slider_ = &inset<toolkit::Slider>("Brightness");
      slider_->setValue(static_cast<float>(brightness->percent) / 100);
      slider_->setOnChange([this](float value) {
        const int percent = std::max(services::kMinimumBrightnessPercent,
                                     static_cast<int>(std::lround(value * 100)));
        context_.backlight.setBrightness(percent, context_.report("Brightness"));
      });
    }

    caption("Appearance");
    auto& theme = toggle("Dark theme", context_.theme.dark(), [this](bool on) {
      context_.theme.setDark(on, context_.report("Appearance"));
    });
    icon(theme, "appearance");
    const services::PreferenceState preferences = context_.preferences.state();
    const auto wallpaper = static_cast<std::size_t>(preferences.wallpaper);
    auto& background = link("Wallpaper", toolkit::kWallpaperNames.at(wallpaper), [this, wallpaper] {
      dropdown("Wallpaper", {toolkit::kWallpaperNames.begin(), toolkit::kWallpaperNames.end()},
               wallpaper, [this](std::size_t chosen) {
                 context_.preferences.update([chosen](services::PreferenceState& next) {
                   next.wallpaper = static_cast<int>(chosen);
                 });
               });
    });
    icon(background, "wallpaper");

    gap();
    link("Screen timeout", timeoutName(preferences.lockSeconds), [this, preferences] {
      std::vector<std::string> names;
      std::size_t selected = 0;
      for (std::size_t i = 0; i < kTimeouts.size(); ++i) {
        names.push_back(timeoutName(kTimeouts[i]));
        if (kTimeouts[i] == preferences.lockSeconds) {
          selected = i;
        }
      }
      dropdown("Screen timeout", names, selected, [this](std::size_t chosen) {
        context_.preferences.update(
            [chosen](services::PreferenceState& next) { next.lockSeconds = kTimeouts.at(chosen); });
      });
    });
    note("The screen locks when it turns off.");
    shape_ = shape();
  }

  // The slider follows in place, so that a drag is not interrupted.
  void update() override {
    if (shape() != shape_) {
      repopulate();
      return;
    }
    if (const auto& brightness = context_.backlight.state(); brightness && slider_) {
      slider_->setValue(static_cast<float>(brightness->percent) / 100);
    }
  }

 private:
  std::string shape() const {
    const services::PreferenceState& preferences = context_.preferences.state();
    return std::string(context_.backlight.state() ? "b" : "") +
           (context_.theme.dark() ? "d" : "l") + std::to_string(preferences.wallpaper) + ' ' +
           std::to_string(preferences.lockSeconds);
  }

  toolkit::Slider* slider_ = nullptr;
  std::string shape_;
};

class SoundScreen final : public SettingsScreen {
 public:
  explicit SoundScreen(Settings& settings) : SettingsScreen(settings, "Sound") {
    watch(context_.audio.changed());
  }

  bool loaded() const override { return context_.audio.settled(); }
  void populate() override {
    output_ = nullptr;
    input_ = nullptr;
    const auto& volume = context_.audio.state();
    if (!volume) {
      state("The sound server is not running");
      shape_ = shape();
      return;
    }
    caption("Volume");
    output_ = &inset<toolkit::Slider>("Volume");
    output_->setValue(static_cast<float>(volume->level));
    output_->setOnChange([this](float value) {
      context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
    });
    toggle("Mute", volume->muted,
           [this](bool on) { context_.audio.setMuted(on, context_.report("Mute")); });
    if (!context_.audio.ports().empty()) {
      caption("Play sound on");
      for (const services::OutputPort& port : context_.audio.ports()) {
        choice(port.description, port.active, [this, name = port.name] {
          context_.audio.setPort(name, context_.report("Output"));
        });
      }
    }
    if (const auto& microphone = context_.audio.input()) {
      caption("Microphone");
      input_ = &inset<toolkit::Slider>("Microphone level");
      input_->setValue(static_cast<float>(microphone->level));
      input_->setOnChange([this](float value) {
        context_.audio.setInputVolume(static_cast<double>(value), context_.report("Microphone"));
      });
      toggle("Mute microphone", microphone->muted,
             [this](bool on) { context_.audio.setInputMuted(on, context_.report("Microphone")); });
    }
    shape_ = shape();
  }

  // Sliders follow in place, so that a drag is not interrupted.
  void update() override {
    if (shape() != shape_) {
      repopulate();
      return;
    }
    if (const auto& volume = context_.audio.state(); volume && output_) {
      output_->setValue(static_cast<float>(volume->level));
    }
    if (const auto& microphone = context_.audio.input(); microphone && input_) {
      input_->setValue(static_cast<float>(microphone->level));
    }
  }

 private:
  std::string shape() const {
    std::string result;
    if (const auto& volume = context_.audio.state()) {
      result += volume->muted ? "m" : "o";
    }
    for (const services::OutputPort& port : context_.audio.ports()) {
      result += port.name + (port.active ? "*" : "");
    }
    if (const auto& microphone = context_.audio.input()) {
      result += microphone->muted ? "M" : "O";
    }
    return result;
  }

  toolkit::Slider* output_ = nullptr;
  toolkit::Slider* input_ = nullptr;
  std::string shape_;
};

class NotificationsScreen final : public SettingsScreen {
 public:
  explicit NotificationsScreen(Settings& settings) : SettingsScreen(settings, "Notifications") {
    watch(context_.preferences.changed());
  }

  void populate() override {
    const services::PreferenceState preferences = context_.preferences.state();
    toggle("Show on lock screen", preferences.lockNotifications, [this](bool on) {
      context_.preferences.update(
          [on](services::PreferenceState& next) { next.lockNotifications = on; });
    });
    note("When off, the lock screen shows only how many notifications wait.");
    caption("Waiting");
    plain<NotificationList>(context_);
  }
};

class BatteryScreen final : public SettingsScreen {
 public:
  explicit BatteryScreen(Settings& settings) : SettingsScreen(settings, "Battery") {
    watch(context_.power.changed());
  }

  bool loaded() const override { return context_.power.settled(); }
  void populate() override {
    const auto& power = context_.power.state();
    const auto details = services::batteryDetails();
    if (!(power && power->battery) && !details) {
      state("No battery information is available");
      return;
    }
    if (power && power->battery) {
      row("Charge", std::to_string(power->battery->percent) + "%");
      switch (power->battery->charge) {
        case services::ChargeState::Charging:
          row("State", "Charging");
          break;
        case services::ChargeState::Discharging:
          row("State", "On battery");
          break;
        case services::ChargeState::Full:
          row("State", "Full");
          break;
        case services::ChargeState::Unknown:
          break;
      }
    }

    if (!details) {
      return;
    }
    caption("Details");
    if (!details->health.empty()) {
      row("Health", details->health);
    }
    if (!details->technology.empty()) {
      row("Technology", details->technology);
    }
    if (details->temperature) {
      row("Temperature", fixed(*details->temperature, "\u00b0C"));
    }
    if (details->voltage) {
      row("Voltage", fixed(*details->voltage, "V"));
    }
    if (details->current) {
      row("Current", fixed(*details->current, "A"));
    }
  }
};

Settings::Factory deviceScreen(std::string path) {
  return [path = std::move(path)](Settings& settings) {
    return std::make_unique<DeviceScreen>(settings, path);
  };
}

Settings::Factory pairScreen() {
  return [](Settings& settings) { return std::make_unique<PairScreen>(settings); };
}

template <typename Screen>
Settings::Factory make() {
  return [](Settings& settings) { return std::make_unique<Screen>(settings); };
}

}  // namespace

Settings::Factory bluetoothScreen() { return make<BluetoothScreen>(); }
Settings::Factory displayScreen() { return make<DisplayScreen>(); }
Settings::Factory soundScreen() { return make<SoundScreen>(); }
Settings::Factory notificationsScreen() { return make<NotificationsScreen>(); }
Settings::Factory batteryScreen() { return make<BatteryScreen>(); }

}  // namespace veyrune::interface
