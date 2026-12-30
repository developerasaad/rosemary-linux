// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Input devices and text inputs. Internal to the compositor.
#pragma once

#include <cstdint>
#include <set>

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

struct KeyboardDevice {
  wlr_keyboard* keyboard = nullptr;
  wlr_keyboard owned{};  // the virtual one only
  bool isVirtual = false;
  std::set<std::uint32_t> consumed;  // keys whose release is the system's too
  Listener key;
  Listener modifiers;
  Listener destroy;

  ~KeyboardDevice() {
    key.disconnect();
    modifiers.disconnect();
    destroy.disconnect();
    if (isVirtual) {
      wlr_keyboard_finish(&owned);
    }
  }
};

struct TextInput {
  wlr_text_input_v3* handle = nullptr;
  Listener enable;
  Listener commit;
  Listener disable;
  Listener destroy;
};

}  // namespace veyrune::graphics
