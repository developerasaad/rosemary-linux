// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// What the shared dialog shows for the connectivity tiles of QuickSettings.
#pragma once

#include <memory>

#include "Interface/Presentation/Context.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::screens {

// The Wi-Fi networks in range; choosing one connects to it.
std::unique_ptr<ui::View> wifiContent(Context& context);
// The paired Bluetooth devices; choosing one connects or disconnects it.
std::unique_ptr<ui::View> bluetoothContent(Context& context);

}  // namespace veyrune::screens
