// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Presentation/InputMethod.h"

#include <glib.h>
#include <linux/input-event-codes.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdlib>

#include "Foundation/UniqueFd.h"
#include "input-method-unstable-v2-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"

namespace veyrune::interface {

struct InputMethod::Listener {
  static InputMethod* self(void* data) { return static_cast<InputMethod*>(data); }

  static void activate(void* data, zwp_input_method_v2*) {
    self(data)->pending_ = true;
    // A newly focused field starts as plain text, as the protocol has it.
    self(data)->pendingPurpose_ = toolkit::KeyboardPurpose::Text;
  }
  static void deactivate(void* data, zwp_input_method_v2*) { self(data)->pending_ = false; }
  static void surroundingText(void*, zwp_input_method_v2*, const char*, std::uint32_t,
                              std::uint32_t) {}
  static void textChangeCause(void*, zwp_input_method_v2*, std::uint32_t) {}
  static void contentType(void* data, zwp_input_method_v2*, std::uint32_t, std::uint32_t purpose) {
    switch (purpose) {
      case ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD:
      case ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PIN:
        self(data)->pendingPurpose_ = toolkit::KeyboardPurpose::Password;
        break;
      case ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL:
        self(data)->pendingPurpose_ = toolkit::KeyboardPurpose::Email;
        break;
      case ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_URL:
        self(data)->pendingPurpose_ = toolkit::KeyboardPurpose::Url;
        break;
      default:
        self(data)->pendingPurpose_ = toolkit::KeyboardPurpose::Text;
    }
  }
  static void done(void* data, zwp_input_method_v2*) {
    InputMethod* method = self(data);
    ++method->serial_;
    const bool changed =
        method->active_ != method->pending_ || method->purpose_ != method->pendingPurpose_;
    method->active_ = method->pending_;
    method->purpose_ = method->pendingPurpose_;
    // Every update of an active field is reported, as a tap on it asks again.
    if ((changed || method->active_) && method->changed_) {
      method->changed_();
    }
  }
  static void unavailable(void* data, zwp_input_method_v2*) {
    g_warning("another input method is active");
    self(data)->active_ = false;
  }

  static const zwp_input_method_v2_listener kListener;
};

const zwp_input_method_v2_listener InputMethod::Listener::kListener = {
    .activate = activate,
    .deactivate = deactivate,
    .surrounding_text = surroundingText,
    .text_change_cause = textChangeCause,
    .content_type = contentType,
    .done = done,
    .unavailable = unavailable,
};

InputMethod::~InputMethod() {
  if (keyboard_) {
    zwp_virtual_keyboard_v1_destroy(keyboard_);
  }
  if (method_) {
    zwp_input_method_v2_destroy(method_);
  }
  if (keyboards_) {
    zwp_virtual_keyboard_manager_v1_destroy(keyboards_);
  }
  if (methods_) {
    zwp_input_method_manager_v2_destroy(methods_);
  }
  xkb_keymap_unref(keymap_);
  xkb_context_unref(context_);
}

void InputMethod::bind(wl_registry* registry, std::uint32_t name, std::string_view interface) {
  if (interface == zwp_input_method_manager_v2_interface.name) {
    methods_ = static_cast<zwp_input_method_manager_v2*>(
        wl_registry_bind(registry, name, &zwp_input_method_manager_v2_interface, 1));
  } else if (interface == zwp_virtual_keyboard_manager_v1_interface.name) {
    keyboards_ = static_cast<zwp_virtual_keyboard_manager_v1*>(
        wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1));
  }
}

foundation::Result<void> InputMethod::start(toolkit::Display& display) {
  if (!methods_ || !keyboards_ || !display.seat()) {
    return foundation::Error{"keyboard", "the compositor offers no input method"};
  }
  context_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  keymap_ = context_ ? xkb_keymap_new_from_names(context_, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS)
                     : nullptr;
  if (!keymap_) {
    return foundation::Error{"keyboard", "cannot make a keymap"};
  }
  char* text = xkb_keymap_get_as_string(keymap_, XKB_KEYMAP_FORMAT_TEXT_V1);
  if (!text) {
    return foundation::Error{"keyboard", "cannot write the keymap"};
  }
  const std::size_t size = strlen(text) + 1;
  const foundation::UniqueFd file(memfd_create("veyrune-keymap", MFD_CLOEXEC));
  const bool written = file && write(file.get(), text, size) == static_cast<ssize_t>(size);
  std::free(text);
  if (!written) {
    return foundation::Error{"keyboard", "cannot share the keymap"};
  }
  method_ = zwp_input_method_manager_v2_get_input_method(methods_, display.seat());
  zwp_input_method_v2_add_listener(method_, &Listener::kListener, this);
  keyboard_ = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboards_, display.seat());
  zwp_virtual_keyboard_v1_keymap(keyboard_, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, file.get(),
                                 static_cast<std::uint32_t>(size));
  return {};
}

void InputMethod::type(const toolkit::KeyEvent& event) {
  if (!method_) {
    return;
  }
  const std::uint32_t symbol =
      event.keysym != 0 || event.text.size() != 1
          ? event.keysym
          : static_cast<std::uint32_t>(static_cast<unsigned char>(event.text.front()));
  if (!event.pressed) {
    release(symbol);
    return;
  }
  // Text without a combination goes as text, so that it never arrives twice.
  if (!event.text.empty() && !event.control && !event.alt && !event.logo &&
      static_cast<unsigned char>(event.text.front()) >= 0x20) {
    zwp_input_method_v2_commit_string(method_, event.text.c_str());
    zwp_input_method_v2_commit(method_, serial_);
    return;
  }
  if (!event.repeated) {
    press(symbol, event);
  }
}

void InputMethod::press(std::uint32_t keysym, const toolkit::KeyEvent& event) {
  xkb_keycode_t code = 0;
  bool shift = event.shift;
  for (xkb_keycode_t each = xkb_keymap_min_keycode(keymap_);
       each <= xkb_keymap_max_keycode(keymap_) && code == 0; ++each) {
    for (xkb_level_index_t level = 0; level < 2; ++level) {
      const xkb_keysym_t* symbols = nullptr;
      if (xkb_keymap_key_get_syms_by_level(keymap_, each, 0, level, &symbols) == 1 &&
          symbols[0] == keysym) {
        code = each;
        shift = shift || level == 1;
        break;
      }
    }
  }
  if (code == 0) {
    return;
  }
  const auto mask = [this](bool wanted, const char* name) {
    const xkb_mod_index_t index = xkb_keymap_mod_get_index(keymap_, name);
    return wanted && index != XKB_MOD_INVALID ? 1U << index : 0U;
  };
  const std::uint32_t modifiers =
      mask(shift, XKB_MOD_NAME_SHIFT) | mask(event.control, XKB_MOD_NAME_CTRL) |
      mask(event.alt, XKB_MOD_NAME_ALT) | mask(event.logo, XKB_MOD_NAME_LOGO);
  zwp_virtual_keyboard_v1_modifiers(keyboard_, modifiers, 0, 0, 0);
  held_[keysym] = code;
  sendKeycode(code, true);
}

void InputMethod::release(std::uint32_t keysym) {
  const auto found = held_.find(keysym);
  if (found == held_.end()) {
    return;
  }
  sendKeycode(found->second, false);
  held_.erase(found);
  if (held_.empty()) {
    zwp_virtual_keyboard_v1_modifiers(keyboard_, 0, 0, 0, 0);
  }
}

void InputMethod::releaseKeys() {
  while (!held_.empty()) {
    release(held_.begin()->first);
  }
}

void InputMethod::sendKeycode(std::uint32_t code, bool down) {
  const auto time = static_cast<std::uint32_t>(g_get_monotonic_time() / 1000);
  // The protocol counts keys as the kernel does, eight below XKB.
  zwp_virtual_keyboard_v1_key(
      keyboard_, time, code - 8,
      down ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
}

}  // namespace veyrune::interface
