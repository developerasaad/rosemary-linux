// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the shared dialog shows for the connectivity tiles of QuickSettings.
#pragma once

#include <memory>

#include "Interface/Components/Context.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The Wi-Fi networks in range; choosing one connects to it.
std::unique_ptr<toolkit::View> wifiContent(Context& context);
// The paired Bluetooth devices; choosing one connects or disconnects it.
std::unique_ptr<toolkit::View> bluetoothContent(Context& context);

}  // namespace veyrune::interface
