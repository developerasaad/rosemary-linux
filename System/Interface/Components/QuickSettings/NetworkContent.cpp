// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/QuickSettings/NetworkContent.h"

#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Network/NetworkList.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {
namespace {

class BluetoothDevices final : public toolkit::Linear {
 public:
  explicit BluetoothDevices(Context& context)
      : toolkit::Linear(toolkit::Axis::Vertical), context_(context) {
    subscription_ = context_.bluetooth.changed().connect([this] { refresh(); });
    refresh();
  }

 private:
  void refresh() {
    clearChildren();
    const auto& state = context_.bluetooth.state();
    bool any = false;
    if (state && state->powered) {
      for (const services::BluetoothDevice& device : state->devices) {
        if (!device.paired) {
          continue;
        }
        any = true;
        auto& row = emplace<toolkit::ListRow>(device.name);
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
      emplace<toolkit::Label>(state && !state->powered ? "Bluetooth is off" : "No paired devices",
                              toolkit::TextRole::Label, toolkit::ColorRole::TextSecondary);
    }
    requestLayout();
  }

  Context& context_;
  services::Subscription subscription_;
};

}  // namespace

std::unique_ptr<toolkit::View> wifiContent(Context& context) {
  context.network.scan({});
  return std::make_unique<NetworkList>(context, NetworkList::Actions{});
}

std::unique_ptr<toolkit::View> bluetoothContent(Context& context) {
  return std::make_unique<BluetoothDevices>(context);
}

}  // namespace veyrune::interface
