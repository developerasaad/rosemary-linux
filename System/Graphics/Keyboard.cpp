// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Keyboard.h"

#include <utility>

namespace veyrune::graphics {

Keyboard::Keyboard() : context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {}

bool Keyboard::setKeymap(std::string_view keymap) {
  if (!context_) {
    return false;
  }
  foundation::Handle<xkb_keymap, xkb_keymap_unref> map(
      xkb_keymap_new_from_buffer(context_.get(), keymap.data(), keymap.size(),
                                 XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS));
  if (!map) {
    return false;
  }
  foundation::Handle<xkb_state, xkb_state_unref> state(xkb_state_new(map.get()));
  if (!state) {
    return false;
  }
  keymap_ = std::move(map);
  state_ = std::move(state);
  return true;
}

void Keyboard::setModifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
                            std::uint32_t group) {
  if (state_) {
    xkb_state_update_mask(state_.get(), depressed, latched, locked, 0, 0, group);
  }
}

std::optional<KeyEvent> Keyboard::translate(std::uint32_t code, bool pressed) const {
  if (!state_) {
    return std::nullopt;
  }
  // XKB key codes are evdev codes plus 8.
  const xkb_keycode_t key = code + 8;
  KeyEvent event;
  event.keysym = xkb_state_key_get_one_sym(state_.get(), key);
  event.pressed = pressed;
  event.control =
      xkb_state_mod_name_is_active(state_.get(), XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
  event.shift =
      xkb_state_mod_name_is_active(state_.get(), XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
  char text[32] = {};
  if (pressed && xkb_state_key_get_utf8(state_.get(), key, text, sizeof(text)) > 0) {
    // Return, Backspace and control combinations are keys, not text.
    const auto first = static_cast<unsigned char>(text[0]);
    if (first >= 0x20 && first != 0x7f) {
      event.text = text;
    }
  }
  return event;
}

bool Keyboard::repeats(std::uint32_t code) const {
  return keymap_ && xkb_keymap_key_repeats(keymap_.get(), code + 8) != 0;
}

}  // namespace veyrune::graphics
