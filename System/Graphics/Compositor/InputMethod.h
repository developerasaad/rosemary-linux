// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Text input: relays between the focused application's text-input-v3 and the
// on-screen keyboard, which is an input-method-v2 of the interface. As on
// Android, the keyboard comes when a text field is focused or tapped, and goes
// when the user dismisses it with back until a field is tapped again. Internal to
// the compositor.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "Graphics/Compositor/Listener.h"
#include "Graphics/Compositor/Wlroots.h"

namespace veyrune::graphics {

class InputMethodRelay {
 public:
  // keyboard is called for each virtual keyboard of the input method.
  InputMethodRelay(wl_display* display, wlr_seat* seat,
                   std::function<void(wlr_input_device*)> keyboard);
  InputMethodRelay(const InputMethodRelay&) = delete;
  InputMethodRelay& operator=(const InputMethodRelay&) = delete;

  // The keyboard focus moved.
  void focusChanged(wlr_surface* focused);
  // The user tapped a surface of this client, y below its top. As on Android,
  // only a tap on a text field brings the keyboard up: a field that merely takes
  // the focus does not. surface is compared, never used.
  void tapped(wl_client* client, const wlr_surface* surface, double y);
  // Hides the keyboard until the next tap; false when it was not shown.
  bool dismiss();
  bool shown() const { return active_; }

 private:
  struct TextInput {
    wlr_text_input_v3* handle = nullptr;
    Listener enable;
    Listener commit;
    Listener disable;
    Listener destroy;
  };
  TextInput* focused() const;
  // Whether this field's client was tapped just now.
  bool tappedNow(const TextInput& input) const;
  void addTextInput(wlr_text_input_v3* handle);
  void setInputMethod(wlr_input_method_v2* method);
  void update(bool stateChanged);
  void forward();

  wlr_seat* seat_;
  std::function<void(wlr_input_device*)> keyboard_;
  wlr_surface* surface_ = nullptr;
  wlr_input_method_v2* method_ = nullptr;
  std::vector<std::unique_ptr<TextInput>> inputs_;
  bool active_ = false;
  bool dismissed_ = true;
  wl_client* tappedClient_ = nullptr;
  std::int64_t tappedAt_ = 0;
  Listener newTextInput_;
  Listener newMethod_;
  Listener methodCommit_;
  Listener methodDestroy_;
  Listener newVirtualKeyboard_;
  Listener surfaceDestroy_;
};

}  // namespace veyrune::graphics
