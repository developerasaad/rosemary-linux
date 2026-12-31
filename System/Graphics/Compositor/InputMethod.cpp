// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Graphics/Compositor/InputMethod.h"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace veyrune::graphics {

namespace {

// A field that asks for text this soon after a tap on its application was the
// one tapped.
constexpr std::int64_t kTapWindow = 500 * 1000;  // microseconds
// Half a touch target: how far from the text cursor's line a tap is still on the
// field.
constexpr double kLineReach = 24;

wl_client* clientOf(wlr_text_input_v3* handle) { return wl_resource_get_client(handle->resource); }

}  // namespace

InputMethodRelay::InputMethodRelay(wl_display* display, wlr_seat* seat,
                                   std::function<void(wlr_input_device*)> keyboard)
    : seat_(seat), keyboard_(std::move(keyboard)) {
  wlr_text_input_manager_v3* textInputs = wlr_text_input_manager_v3_create(display);
  newTextInput_.connect(textInputs->events.text_input, [this](void* data) {
    addTextInput(static_cast<wlr_text_input_v3*>(data));
  });
  wlr_input_method_manager_v2* methods = wlr_input_method_manager_v2_create(display);
  newMethod_.connect(methods->events.input_method, [this](void* data) {
    setInputMethod(static_cast<wlr_input_method_v2*>(data));
  });
  wlr_virtual_keyboard_manager_v1* keyboards = wlr_virtual_keyboard_manager_v1_create(display);
  newVirtualKeyboard_.connect(keyboards->events.new_virtual_keyboard, [this](void* data) {
    auto* added = static_cast<wlr_virtual_keyboard_v1*>(data);
    keyboard_(&added->keyboard.base);
  });
}

void InputMethodRelay::focusChanged(wlr_surface* focused) {
  if (focused == surface_) {
    return;
  }
  surfaceDestroy_.disconnect();
  surface_ = focused;
  dismissed_ = true;
  if (surface_) {
    surfaceDestroy_.connect(surface_->events.destroy, [this](void*) { focusChanged(nullptr); });
  }
  for (const auto& input : inputs_) {
    wlr_text_input_v3* handle = input->handle;
    if (handle->focused_surface && handle->focused_surface != surface_) {
      wlr_text_input_v3_send_leave(handle);
    }
    if (surface_ && !handle->focused_surface &&
        clientOf(handle) == wl_resource_get_client(surface_->resource)) {
      wlr_text_input_v3_send_enter(handle, surface_);
    }
  }
  update(false);
}

// Clients tell the compositor of a tap on a field by asking for text again, which
// opens the keyboard. Some, as terminals, ask for nothing more while the field
// stays focused: for them a tap on the text cursor's line is a tap on the field.
void InputMethodRelay::tapped(wl_client* client, const wlr_surface* surface, double y) {
  tappedClient_ = client;
  tappedAt_ = g_get_monotonic_time();
  const TextInput* input = focused();
  if (!dismissed_ || !input || clientOf(input->handle) != client ||
      input->handle->focused_surface != surface ||
      !(input->handle->active_features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE)) {
    return;
  }
  const wlr_box& cursor = input->handle->current.cursor_rectangle;
  const double line = cursor.y + cursor.height / 2.0;
  if (std::abs(y - line) <= std::max(static_cast<double>(cursor.height), kLineReach)) {
    dismissed_ = false;
    update(false);
  }
}

bool InputMethodRelay::tappedNow(const TextInput& input) const {
  return clientOf(input.handle) == tappedClient_ && g_get_monotonic_time() - tappedAt_ < kTapWindow;
}

bool InputMethodRelay::dismiss() {
  if (!active_) {
    return false;
  }
  dismissed_ = true;
  update(false);
  return true;
}

InputMethodRelay::TextInput* InputMethodRelay::focused() const {
  for (const auto& input : inputs_) {
    if (input->handle->focused_surface && input->handle->current_enabled) {
      return input.get();
    }
  }
  return nullptr;
}

void InputMethodRelay::addTextInput(wlr_text_input_v3* handle) {
  auto owned = std::make_unique<TextInput>();
  TextInput* input = owned.get();
  input->handle = handle;
  // Once shown, the keyboard follows the client from field to field.
  const auto asked = [this, input](void*) {
    if (tappedNow(*input)) {
      dismissed_ = false;
    }
    update(true);
  };
  input->enable.connect(handle->events.enable, asked);
  input->commit.connect(handle->events.commit, asked);
  input->disable.connect(handle->events.disable, [this](void*) { update(false); });
  input->destroy.connect(handle->events.destroy, [this, input](void*) {
    InputMethodRelay* self = this;
    std::erase_if(inputs_, [input](const auto& each) { return each.get() == input; });
    self->update(false);
  });
  inputs_.push_back(std::move(owned));
  if (surface_ && clientOf(handle) == wl_resource_get_client(surface_->resource)) {
    wlr_text_input_v3_send_enter(handle, surface_);
  }
}

void InputMethodRelay::setInputMethod(wlr_input_method_v2* method) {
  if (method_ || method->seat != seat_) {
    wlr_input_method_v2_send_unavailable(method);
    return;
  }
  method_ = method;
  active_ = false;
  methodCommit_.connect(method->events.commit, [this](void*) { forward(); });
  methodDestroy_.connect(method->events.destroy, [this](void*) {
    methodCommit_.disconnect();
    methodDestroy_.disconnect();
    method_ = nullptr;
    active_ = false;
  });
  update(false);
}

void InputMethodRelay::update(bool stateChanged) {
  TextInput* input = focused();
  const bool wanted = input && !dismissed_;
  if (!method_) {
    active_ = false;
    return;
  }
  if (!wanted) {
    if (active_) {
      active_ = false;
      wlr_input_method_v2_send_deactivate(method_);
      wlr_input_method_v2_send_done(method_);
    }
    return;
  }
  if (active_ && !stateChanged) {
    return;
  }
  const wlr_text_input_v3_state& state = input->handle->current;
  if (!active_) {
    active_ = true;
    wlr_input_method_v2_send_activate(method_);
  }
  const std::uint32_t features = input->handle->active_features;
  if (features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) {
    wlr_input_method_v2_send_surrounding_text(method_,
                                              state.surrounding.text ? state.surrounding.text : "",
                                              state.surrounding.cursor, state.surrounding.anchor);
    wlr_input_method_v2_send_text_change_cause(method_, state.text_change_cause);
  }
  if (features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE) {
    wlr_input_method_v2_send_content_type(method_, state.content_type.hint,
                                          state.content_type.purpose);
  }
  wlr_input_method_v2_send_done(method_);
}

void InputMethodRelay::forward() {
  TextInput* input = focused();
  if (!input || !method_) {
    return;
  }
  const wlr_input_method_v2_state& state = method_->current;
  wlr_text_input_v3* handle = input->handle;
  if (state.preedit.text) {
    wlr_text_input_v3_send_preedit_string(handle, state.preedit.text, state.preedit.cursor_begin,
                                          state.preedit.cursor_end);
  }
  if (state.commit_text) {
    wlr_text_input_v3_send_commit_string(handle, state.commit_text);
  }
  if (state.delete_.before_length || state.delete_.after_length) {
    wlr_text_input_v3_send_delete_surrounding_text(handle, state.delete_.before_length,
                                                   state.delete_.after_length);
  }
  wlr_text_input_v3_send_done(handle);
}

}  // namespace veyrune::graphics
