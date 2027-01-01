// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the shared dialog shows for the connectivity tiles of QuickSettings: the
// radio's switch, and what it lists while on. Both follow the services, which
// hold the state; nothing here keeps a copy of it.

#pragma once

#include <memory>

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The switch of the whole radio, for the dialog's title line.
std::unique_ptr<toolkit::View> wifiSwitch(Context& context);
std::unique_ptr<toolkit::View> bluetoothSwitch(Context& context);

// The Wi-Fi networks in range; choosing one connects to it. It looks for them
// as it appears and as Wi-Fi is turned on.
std::unique_ptr<toolkit::View> wifiContent(Context& context);

// The paired Bluetooth devices; choosing one connects or disconnects it.
std::unique_ptr<toolkit::View> bluetoothContent(Context& context);

}  // namespace veyrune::interface
