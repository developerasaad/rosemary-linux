// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Interface/Components/QuickSettings/NetworkContent.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Network/NetworkList.h"
#include "Interface/Components/Switch.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {
namespace {

// What a radio's switch shows and does, as its service has it.
struct Radio {
  bool available = false;
  bool on = false;
  bool waiting = false;  // asked to turn, and not answered yet
};

// A switch that follows one of the services' radios. While a change is under
// way it shows where the radio is going and takes no other.
class RadioSwitch final : public toolkit::View {
 public:
  RadioSwitch(std::string label, services::Signal& changed, std::function<Radio()> read,
              std::function<void(bool)> turn)
      : read_(std::move(read)), turn_(std::move(turn)) {
    switch_ = &emplace<toolkit::Switch>(std::move(label));
    switch_->setOnToggle([this](bool on) {
      if (!read_().waiting) {
        turn_(on);
      }
    });
    subscription_ = changed.connect([this] { refresh(); });
    refresh();
  }

 private:
  void refresh() {
    const Radio radio = read_();
    switch_->setEnabled(radio.available);
    switch_->setOn(radio.on);
  }

  std::function<Radio()> read_;
  std::function<void(bool)> turn_;
  toolkit::Switch* switch_ = nullptr;
  services::Subscription subscription_;
};

// The networks, looked for when the dialog opens with Wi-Fi on and when it is
// turned on while open; NetworkManager scans on its own in between.
class WifiNetworks final : public toolkit::Linear {
 public:
  explicit WifiNetworks(Context& context)
      : toolkit::Linear(toolkit::Axis::Vertical), context_(context) {
    emplace<NetworkList>(context_, NetworkList::Actions{});
    subscription_ = context_.network.changed().connect([this] { follow(); });
    follow();
  }

 private:
  void follow() {
    const auto& state = context_.network.state();
    const bool on = state && state->wifiEnabled;
    if (on && !on_) {
      context_.network.scan({});
    }
    on_ = on;
  }

  Context& context_;
  bool on_ = false;
  services::Subscription subscription_;
};

class BluetoothDevices final : public toolkit::Linear {
 public:
  explicit BluetoothDevices(Context& context)
      : toolkit::Linear(toolkit::Axis::Vertical), context_(context) {
    subscription_ = context_.bluetooth.changed().connect([this] { refresh(); });
    refresh();
  }

 private:
  void refresh() {
    const auto& state = context_.bluetooth.state();
    const bool on = state && state->powered;
    std::vector<std::string> paired;
    if (on) {
      for (const services::BluetoothDevice& device : state->devices) {
        if (device.paired) {
          paired.push_back(device.path);
        }
      }
    }
    // Rows are kept while the devices are the same, so that a touch in progress
    // is not lost as they connect.
    if (paired.empty()) {
      clearChildren();
      rows_.clear();
      shown_.clear();
      emplace<toolkit::Label>(!state || state->powered                ? "No paired devices"
                              : state->requestedPower.value_or(false) ? "Turning on Bluetooth\u2026"
                                                                      : "Bluetooth is off",
                              toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary);
      return;
    }
    if (paired != shown_) {
      clearChildren();
      rows_.clear();
      shown_ = paired;
      for (const std::string& path : paired) {
        toolkit::ListRow& row = emplace<toolkit::ListRow>(std::string());
        row.setOnClick([this, path] { choose(path); });
        rows_[path] = &row;
      }
    }
    for (const services::BluetoothDevice& device : state->devices) {
      if (const auto found = rows_.find(device.path); found != rows_.end()) {
        found->second->setTitle(device.name);
        found->second->setSubtitle(device.connected ? "Connected" : "Paired");
        found->second->setSelected(device.connected);
      }
    }
  }

  void choose(const std::string& path) {
    const auto& state = context_.bluetooth.state();
    if (!state) {
      return;
    }
    for (const services::BluetoothDevice& device : state->devices) {
      if (device.path != path) {
        continue;
      }
      if (device.connected) {
        context_.bluetooth.disconnect(path, context_.report("Bluetooth"));
      } else {
        context_.bluetooth.connect(path, context_.report("Could not connect"));
      }
      return;
    }
  }

  Context& context_;
  std::vector<std::string> shown_;
  std::map<std::string, toolkit::ListRow*> rows_;
  services::Subscription subscription_;
};

}  // namespace

std::unique_ptr<toolkit::View> wifiSwitch(Context& context) {
  return std::make_unique<RadioSwitch>(
      "Wi-Fi", context.network.changed(),
      [&context] {
        const auto& state = context.network.state();
        if (!state) {
          return Radio{};
        }
        return Radio{.available = state->wifiPresent && state->wifiHardwareEnabled,
                     .on = state->wifiRequested.value_or(state->wifiEnabled),
                     .waiting = state->wifiRequested.has_value()};
      },
      [&context](bool on) { context.network.setWifiEnabled(on, context.report("Wi-Fi")); });
}

std::unique_ptr<toolkit::View> bluetoothSwitch(Context& context) {
  return std::make_unique<RadioSwitch>(
      "Bluetooth", context.bluetooth.changed(),
      [&context] {
        const auto& state = context.bluetooth.state();
        if (!state) {
          return Radio{};
        }
        return Radio{.available = state->adapter,
                     .on = state->requestedPower.value_or(state->powered),
                     .waiting = state->requestedPower.has_value()};
      },
      [&context](bool on) { context.bluetooth.setPowered(on, context.report("Bluetooth")); });
}

std::unique_ptr<toolkit::View> wifiContent(Context& context) {
  return std::make_unique<WifiNetworks>(context);
}

std::unique_ptr<toolkit::View> bluetoothContent(Context& context) {
  return std::make_unique<BluetoothDevices>(context);
}

}  // namespace veyrune::interface
