// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The on-screen keyboard as the applications' input method: input-method-v2 tells
// when a text field wants it and takes the text typed, and a virtual keyboard
// sends the keys that are not text, such as Enter and Backspace.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

#include "Foundation/Result.h"
#include "Interface/Components/Keyboard.h"
#include "Interface/Toolkit/Display.h"
#include "Interface/Toolkit/View.h"

struct wl_registry;
struct xkb_context;
struct xkb_keymap;
struct zwp_input_method_manager_v2;
struct zwp_input_method_v2;
struct zwp_virtual_keyboard_manager_v1;
struct zwp_virtual_keyboard_v1;

namespace veyrune::interface {

class InputMethod {
 public:
  InputMethod() = default;
  ~InputMethod();
  InputMethod(const InputMethod&) = delete;
  InputMethod& operator=(const InputMethod&) = delete;

  // Before connecting the display, so that it sees the globals.
  void bind(wl_registry* registry, std::uint32_t name, std::string_view interface);
  // After connecting; applications get no keyboard when this fails.
  foundation::Result<void> start(toolkit::Display& display);
  // Called when an application starts or stops asking for text.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }
  // Whether an application's text field wants the keyboard.
  bool active() const { return active_; }
  // What that field holds.
  toolkit::KeyboardPurpose purpose() const { return purpose_; }
  // A key of the on-screen keyboard for the application.
  void type(const toolkit::KeyEvent& event);

 private:
  struct Listener;
  void sendKey(std::uint32_t keysym, bool shift, bool control);

  zwp_input_method_manager_v2* methods_ = nullptr;
  zwp_virtual_keyboard_manager_v1* keyboards_ = nullptr;
  zwp_input_method_v2* method_ = nullptr;
  zwp_virtual_keyboard_v1* keyboard_ = nullptr;
  xkb_context* context_ = nullptr;
  xkb_keymap* keymap_ = nullptr;
  std::function<void()> changed_;
  // The state of the pending update and of the last one done.
  bool pending_ = false;
  bool active_ = false;
  toolkit::KeyboardPurpose pendingPurpose_ = toolkit::KeyboardPurpose::Text;
  toolkit::KeyboardPurpose purpose_ = toolkit::KeyboardPurpose::Text;
  std::uint32_t serial_ = 0;  // of done events, which commit() refers to
};

}  // namespace veyrune::interface
