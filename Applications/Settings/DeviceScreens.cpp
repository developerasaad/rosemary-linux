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

  void populate() override {
    const auto& state = context_.bluetooth.state();
    if (!state || !state->adapter) {
      note("No Bluetooth adapter is available");
      return;
    }
    toggle("Use Bluetooth", state->powered,
           [this](bool on) { context_.bluetooth.setPowered(on, context_.report("Bluetooth")); });
    if (!state->powered) {
      note("Turn on Bluetooth to connect devices");
      return;
    }
    link("Pair new device", {}, [this] { settings_.push(pairScreen()); });
    section("Paired devices");
    bool any = false;
    for (const services::BluetoothDevice& device : state->devices) {
      if (device.paired) {
        any = true;
        link(device.name, device.connected ? "Connected" : "Not connected",
             [this, path = device.path] { settings_.push(deviceScreen(path)); });
      }
    }
    if (!any) {
      note("No devices are paired");
    }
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

  void populate() override {
    note("Make the other device visible. It appears here when found.");
    const auto& state = context_.bluetooth.state();
    if (!state) {
      return;
    }
    for (const services::BluetoothDevice& device : state->devices) {
      if (device.paired) {
        continue;
      }
      auto& found = row(device.name, device.address);
      found.setOnClick([this, path = device.path, name = device.name] {
        context_.message("Pairing with " + name + "\u2026");
        context_.bluetooth.pair(path, context_.report("Could not pair with " + name));
      });
    }
  }
};

class DeviceScreen final : public SettingsScreen {
 public:
  DeviceScreen(Settings& settings, std::string path)
      : SettingsScreen(settings, "Device"), path_(std::move(path)) {
    watch(context_.bluetooth.changed());
  }

  void populate() override {
    const auto& state = context_.bluetooth.state();
    if (!state) {
      return;
    }
    for (const services::BluetoothDevice& device : state->devices) {
      if (device.path != path_) {
        continue;
      }
      section(device.name);
      row("Status", device.connected ? "Connected" : "Not connected");
      row("Address", device.address);
      auto& action = row(device.connected ? "Disconnect" : "Connect");
      action.setOnClick([this, connected = device.connected] {
        if (connected) {
          context_.bluetooth.disconnect(path_, context_.report("Disconnect"));
        } else {
          context_.bluetooth.connect(path_, context_.report("Could not connect"));
        }
      });
      auto& forget = row("Forget device");
      forget.setOnClick([this, name = device.name] {
        context_.dialogs.show(
            {.title = "Forget " + name + "?", .accept = "Forget", .accepted = [this](const auto&) {
               context_.bluetooth.remove(path_, context_.report("Forget"));
               settings_.pop();
             }});
      });
      return;
    }
    note("The device is gone");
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
  }

  void populate() override {
    if (const auto& brightness = context_.backlight.state()) {
      section("Brightness");
      auto& slider = rows().emplace<toolkit::Slider>("Brightness");
      slider.setValue(static_cast<float>(brightness->percent) / 100);
      slider.setOnChange([this](float value) {
        const int percent = std::max(services::kMinimumBrightnessPercent,
                                     static_cast<int>(std::lround(value * 100)));
        context_.backlight.setBrightness(percent, context_.report("Brightness"));
      });
    }
    section("Appearance");
    const services::PreferenceState state = context_.preferences.state();
    toggle("Dark theme", state.dark, [this, state](bool on) {
      auto next = state;
      next.dark = on;
      context_.preferences.set(next);
    });
    const auto wallpaper = static_cast<std::size_t>(state.wallpaper);
    link("Wallpaper", toolkit::kWallpaperNames.at(wallpaper), [this, state, wallpaper] {
      choose("Wallpaper", {toolkit::kWallpaperNames.begin(), toolkit::kWallpaperNames.end()},
             wallpaper, [this, state](std::size_t chosen) {
               auto next = state;
               next.wallpaper = static_cast<int>(chosen);
               context_.preferences.set(next);
             });
    });
    section("Screen");
    link("Screen timeout", timeoutName(state.lockSeconds), [this, state] {
      std::vector<std::string> names;
      std::size_t selected = 0;
      for (std::size_t i = 0; i < kTimeouts.size(); ++i) {
        names.push_back(timeoutName(kTimeouts[i]));
        if (kTimeouts[i] == state.lockSeconds) {
          selected = i;
        }
      }
      choose("Screen timeout", names, selected, [this, state](std::size_t chosen) {
        auto next = state;
        next.lockSeconds = kTimeouts.at(chosen);
        context_.preferences.set(next);
      });
    });
    note("The screen locks when it turns off.");
  }
};

class SoundScreen final : public SettingsScreen {
 public:
  explicit SoundScreen(Settings& settings) : SettingsScreen(settings, "Sound") {
    watch(context_.audio.changed());
  }

  void populate() override {
    output_ = nullptr;
    input_ = nullptr;
    const auto& volume = context_.audio.state();
    if (!volume) {
      note("The sound server is not running");
      return;
    }
    section("Volume");
    output_ = &rows().emplace<toolkit::Slider>("Volume");
    output_->setValue(static_cast<float>(volume->level));
    output_->setOnChange([this](float value) {
      context_.audio.setVolume(static_cast<double>(value), context_.report("Volume"));
    });
    toggle("Mute", volume->muted,
           [this](bool on) { context_.audio.setMuted(on, context_.report("Mute")); });
    if (!context_.audio.ports().empty()) {
      section("Play sound on");
      for (const services::OutputPort& port : context_.audio.ports()) {
        auto& choice = row(port.description);
        choice.setTrailing(port.active ? toolkit::Trailing::Check : toolkit::Trailing::None);
        choice.setOnClick(
            [this, name = port.name] { context_.audio.setPort(name, context_.report("Output")); });
      }
    }
    if (const auto& microphone = context_.audio.input()) {
      section("Microphone");
      input_ = &rows().emplace<toolkit::Slider>("Microphone level");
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
    const services::PreferenceState state = context_.preferences.state();
    toggle(
        "Show content on lock screen", state.lockNotifications,
        [this, state](bool on) {
          auto next = state;
          next.lockNotifications = on;
          context_.preferences.set(next);
        },
        "Otherwise only their number is shown");
    section("Waiting");
    rows().emplace<NotificationList>(context_);
  }
};

class BatteryScreen final : public SettingsScreen {
 public:
  explicit BatteryScreen(Settings& settings) : SettingsScreen(settings, "Battery") {
    watch(context_.power.changed());
  }

  void populate() override {
    const auto& power = context_.power.state();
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
    const auto details = services::batteryDetails();
    if (!details) {
      return;
    }
    section("Details");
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
