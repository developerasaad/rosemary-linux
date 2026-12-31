// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Input devices. Internal to the compositor.
#pragma once

#include <cstdint>
#include <set>

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

struct KeyboardDevice {
  wlr_keyboard* keyboard = nullptr;
  // Initialized only for the compositor's own keyboard, which keyboard then
  // points to.
  wlr_keyboard owned{};
  bool isVirtual = false;
  std::set<std::uint32_t> consumed;  // keys whose release is the system's too
  Listener key;
  Listener modifiers;
  Listener destroy;
  ~KeyboardDevice() {
    key.disconnect();
    modifiers.disconnect();
    destroy.disconnect();
    if (keyboard == &owned) {
      wlr_keyboard_finish(&owned);
    }
  }
};

}  // namespace veyrune::graphics
