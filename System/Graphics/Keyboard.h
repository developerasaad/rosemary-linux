// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <optional>
#include <string_view>

#include "Foundation/Handle.h"
#include "Graphics/Input.h"

namespace veyrune::graphics {

// Turns the key codes of wl_keyboard into keysyms and text with the compositor's
// keymap, which also covers the on-screen keyboard's virtual keyboard.
class Keyboard {
 public:
  Keyboard();

  // A keymap in XKB text format. Returns false and keeps the old one on error.
  bool setKeymap(std::string_view keymap);
  void setModifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
                    std::uint32_t group);
  // The event of an evdev key code, nullopt before a keymap arrived.
  std::optional<KeyEvent> translate(std::uint32_t code, bool pressed) const;

  // Whether holding the key of an evdev key code repeats it.
  bool repeats(std::uint32_t code) const;

 private:
  foundation::Handle<xkb_context, xkb_context_unref> context_;
  foundation::Handle<xkb_keymap, xkb_keymap_unref> keymap_;
  foundation::Handle<xkb_state, xkb_state_unref> state_;
};

}  // namespace veyrune::graphics
