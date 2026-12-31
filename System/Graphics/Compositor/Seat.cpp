// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Input: touch, pointer and keys, text input and the clipboard. Input reaches a
// layer or, when not locked, an application's surface; never both.
#include <fcntl.h>
#include <gio/gio.h>
#include <glib-unix.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <utility>

#include "Graphics/Compositor/Devices.h"
#include "Graphics/Compositor/Server.h"
#include "Graphics/Compositor/Toplevel.h"

namespace veyrune::graphics {

namespace {

// The pointer drives layers as this touch point.
constexpr int kPointerTouch = -1;
constexpr std::size_t kMaxClipboard = 1024 * 1024;

const wlr_keyboard_impl kVirtualKeyboard = {.name = "veyrune-keyboard", .led_update = nullptr};

bool setKeymap(wlr_keyboard* keyboard) {
  xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  if (!context) {
    return false;
  }
  // The default layout, or the one of the XKB_DEFAULT_* variables.
  xkb_keymap* keymap = xkb_keymap_new_from_names(context, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
  const bool set = keymap && wlr_keyboard_set_keymap(keyboard, keymap);
  if (keymap) {
    xkb_keymap_unref(keymap);
  }
  xkb_context_unref(context);
  return set;
}

std::chrono::milliseconds milliseconds(std::uint32_t time) {
  return std::chrono::milliseconds(time);
}

}  // namespace

void Compositor::Impl::initializeSeat() {
  seat = wlr_seat_create(display, "seat0");
  wlr_seat_set_capabilities(
      seat, WL_SEAT_CAPABILITY_TOUCH | WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
  cursor = wlr_cursor_create();
  wlr_cursor_attach_output_layout(cursor, outputLayout);
  cursorImages = wlr_xcursor_manager_create(nullptr, 24);

  virtualKeyboard = std::make_unique<KeyboardDevice>();
  wlr_keyboard_init(&virtualKeyboard->owned, &kVirtualKeyboard, kVirtualKeyboard.name);
  virtualKeyboard->isVirtual = true;
  virtualKeyboard->keyboard = &virtualKeyboard->owned;
  setKeymap(virtualKeyboard->keyboard);
  wlr_seat_set_keyboard(seat, virtualKeyboard->keyboard);

  listeners.newInput.connect(backend->events.new_input, [this](void* data) {
    addInput(static_cast<wlr_input_device*>(data));
  });

  listeners.touchDown.connect(cursor->events.touch_down, [this](void* data) {
    const auto* event = static_cast<wlr_touch_down_event*>(data);
    double x = 0;
    double y = 0;
    wlr_cursor_absolute_to_layout_coords(cursor, &event->touch->base, event->x, event->y, &x, &y);
    wlr_cursor_unset_image(cursor);
    if (delegate.userInput()) {
      touchDown(event->touch_id, x, y, event->time_msec);
    } else {
      droppedTouches.insert(event->touch_id);
    }
  });
  listeners.touchMotion.connect(cursor->events.touch_motion, [this](void* data) {
    const auto* event = static_cast<wlr_touch_motion_event*>(data);
    double x = 0;
    double y = 0;
    wlr_cursor_absolute_to_layout_coords(cursor, &event->touch->base, event->x, event->y, &x, &y);
    delegate.userInput();
    touchMotion(event->touch_id, x, y, event->time_msec);
  });
  listeners.touchUp.connect(cursor->events.touch_up, [this](void* data) {
    const auto* event = static_cast<wlr_touch_up_event*>(data);
    droppedTouches.erase(event->touch_id);
    touchUp(event->touch_id, event->time_msec, false);
  });
  listeners.touchCancel.connect(cursor->events.touch_cancel, [this](void* data) {
    const auto* event = static_cast<wlr_touch_cancel_event*>(data);
    droppedTouches.erase(event->touch_id);
    touchUp(event->touch_id, event->time_msec, true);
  });
  listeners.touchFrame.connect(cursor->events.touch_frame,
                               [this](void*) { wlr_seat_touch_notify_frame(seat); });

  listeners.cursorMotion.connect(cursor->events.motion, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_motion_event*>(data);
    delegate.userInput();
    wlr_cursor_move(cursor, &event->pointer->base, event->delta_x, event->delta_y);
    pointerMoved(event->time_msec);
  });
  listeners.cursorMotionAbsolute.connect(cursor->events.motion_absolute, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
    delegate.userInput();
    wlr_cursor_warp_absolute(cursor, &event->pointer->base, event->x, event->y);
    pointerMoved(event->time_msec);
  });
  listeners.cursorButton.connect(cursor->events.button, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_button_event*>(data);
    if (!delegate.userInput()) {
      return;
    }
    const bool pressed = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
    if (pressed) {
      touchDown(kPointerTouch, cursor->x, cursor->y, event->time_msec);
    } else {
      touchUp(kPointerTouch, event->time_msec, false);
    }
    // Over an application the pointer also stays a pointer.
    if (!locked) {
      wlr_seat_pointer_notify_button(seat, event->time_msec, event->button, event->state);
    }
  });
  listeners.cursorAxis.connect(cursor->events.axis, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_axis_event*>(data);
    delegate.userInput();
    wlr_seat_pointer_notify_axis(seat, event->time_msec, event->orientation, event->delta,
                                 event->delta_discrete, event->source, event->relative_direction);
  });
  listeners.cursorFrame.connect(cursor->events.frame,
                                [this](void*) { wlr_seat_pointer_notify_frame(seat); });

  listeners.setSelection.connect(seat->events.request_set_selection, [this](void* data) {
    const auto* event = static_cast<wlr_seat_request_set_selection_event*>(data);
    wlr_seat_set_selection(seat, event->source, event->serial);
  });

  textInputs = wlr_text_input_manager_v3_create(display);
  listeners.newTextInput.connect(textInputs->events.text_input, [this](void* data) {
    addTextInput(static_cast<wlr_text_input_v3*>(data));
  });
  listeners.keyboardFocus.connect(seat->keyboard_state.events.focus_change,
                                  [this](void*) { updateTextInputFocus(); });
}

void Compositor::Impl::addInput(wlr_input_device* device) {
  switch (device->type) {
    case WLR_INPUT_DEVICE_KEYBOARD: {
      auto owned = std::make_unique<KeyboardDevice>();
      KeyboardDevice* keyboard = owned.get();
      keyboard->keyboard = wlr_keyboard_from_input_device(device);
      if (!setKeymap(keyboard->keyboard)) {
        return;
      }
      wlr_keyboard_set_repeat_info(keyboard->keyboard, 25, 600);
      keyboard->key.connect(keyboard->keyboard->events.key, [this, keyboard](void* data) {
        keyboardKey(*keyboard, *static_cast<wlr_keyboard_key_event*>(data));
      });
      keyboard->modifiers.connect(keyboard->keyboard->events.modifiers, [this, keyboard](void*) {
        wlr_seat_set_keyboard(seat, keyboard->keyboard);
        wlr_seat_keyboard_notify_modifiers(seat, &keyboard->keyboard->modifiers);
      });
      keyboard->destroy.connect(device->events.destroy, [this, keyboard](void*) {
        std::erase_if(keyboards, [keyboard](const auto& each) { return each.get() == keyboard; });
      });
      keyboards.push_back(std::move(owned));
      break;
    }
    case WLR_INPUT_DEVICE_TOUCH:
    case WLR_INPUT_DEVICE_POINTER:
      wlr_cursor_attach_input_device(cursor, device);
      break;
    default:
      break;
  }
}

void Compositor::Impl::keyboardKey(KeyboardDevice& keyboard, const wlr_keyboard_key_event& event) {
  // XKB counts keycodes from 8.
  const xkb_keycode_t code = event.keycode + 8;
  const bool pressed = event.state == WL_KEYBOARD_KEY_STATE_PRESSED;
  xkb_state* state = keyboard.keyboard->xkb_state;
  KeyEvent key;
  key.keysym = xkb_state_key_get_one_sym(state, code);
  key.pressed = pressed;
  key.control =
      xkb_state_mod_name_is_active(state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
  key.shift = xkb_state_mod_name_is_active(state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
  char text[16] = {};
  if (xkb_state_key_get_utf8(state, code, text, sizeof(text)) > 0 &&
      static_cast<unsigned char>(text[0]) >= 0x20 && text[0] != 0x7f) {
    key.text = text;
  }
  // Switching virtual terminals stays possible, for recovery.
  if (session && pressed && key.keysym >= XKB_KEY_XF86Switch_VT_1 &&
      key.keysym <= XKB_KEY_XF86Switch_VT_12) {
    wlr_session_change_vt(session, key.keysym - XKB_KEY_XF86Switch_VT_1 + 1);
    return;
  }
  if (!pressed && keyboard.consumed.erase(event.keycode) > 0) {
    delegate.key(key);
    return;
  }
  if (delegate.key(key)) {
    if (pressed) {
      keyboard.consumed.insert(event.keycode);
    }
    return;
  }
  if (locked) {
    return;
  }
  wlr_seat_set_keyboard(seat, keyboard.keyboard);
  wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode, event.state);
}

void Compositor::Impl::touchDown(int id, double x, double y, std::uint32_t time) {
  double sx = 0;
  double sy = 0;
  wlr_scene_node* found = wlr_scene_node_at(&scene->tree.node, x, y, &sx, &sy);
  if (!found || found->type != WLR_SCENE_NODE_BUFFER) {
    return;
  }
  wlr_scene_buffer* buffer = wlr_scene_buffer_from_node(found);
  TouchPoint point;
  if (wlr_scene_surface* shown = wlr_scene_surface_try_from_buffer(buffer)) {
    if (locked) {
      return;
    }
    point.client = true;
    point.originX = x - sx;
    point.originY = y - sy;
    touches[id] = point;
    if (id == kPointerTouch) {
      wlr_seat_pointer_notify_enter(seat, shown->surface, sx, sy);
    } else {
      wlr_seat_touch_notify_down(seat, shown->surface, time, id, sx, sy);
    }
    return;
  }
  auto* layer = static_cast<SceneLayer*>(found->data);
  if (!layer) {
    return;
  }
  point.layer = layer;
  const SkIRect bounds = layer->bounds();
  point.last = {static_cast<float>(x - bounds.x()), static_cast<float>(y - bounds.y())};
  touches[id] = point;
  layer->content().touch({TouchPhase::Down, id, point.last, milliseconds(time)});
}

void Compositor::Impl::touchMotion(int id, double x, double y, std::uint32_t time) {
  const auto found = touches.find(id);
  if (found == touches.end()) {
    return;
  }
  const TouchPoint point = found->second;
  if (point.client) {
    if (id != kPointerTouch) {
      wlr_seat_touch_notify_motion(seat, time, id, x - point.originX, y - point.originY);
    }
    return;
  }
  const SkIRect bounds = point.layer->bounds();
  found->second.last = {static_cast<float>(x - bounds.x()), static_cast<float>(y - bounds.y())};
  point.layer->content().touch({TouchPhase::Motion, id, found->second.last, milliseconds(time)});
}

void Compositor::Impl::touchUp(int id, std::uint32_t time, bool cancelled) {
  const auto found = touches.find(id);
  if (found == touches.end()) {
    return;
  }
  const TouchPoint point = found->second;
  touches.erase(found);
  if (point.client) {
    if (id == kPointerTouch) {
      return;
    }
    if (!cancelled) {
      wlr_seat_touch_notify_up(seat, time, id);
      return;
    }
    // A cancel covers every touch of the client. A lift instead would make a
    // pressed control act, as on the lock or as the display turns off.
    if (const wlr_touch_point* touch = wlr_seat_touch_get_point(seat, id)) {
      wlr_seat_client* client = touch->client;
      std::erase_if(touches, [this, client](const auto& each) {
        const wlr_touch_point* other =
            each.second.client ? wlr_seat_touch_get_point(seat, each.first) : nullptr;
        return other && other->client == client;
      });
      wlr_seat_touch_notify_cancel(seat, client);
    }
    return;
  }
  point.layer->content().touch(
      {cancelled ? TouchPhase::Cancel : TouchPhase::Up, id, point.last, milliseconds(time)});
}

void Compositor::Impl::cancelTouches(const SceneLayer* layer) {
  std::vector<int> ids;
  for (const auto& [id, point] : touches) {
    if (!layer || point.layer == layer) {
      ids.push_back(id);
    }
  }
  for (const int id : ids) {
    touchUp(id, 0, true);
  }
}

void Compositor::Impl::pointerMoved(std::uint32_t time) {
  wlr_cursor_set_xcursor(cursor, cursorImages, "default");
  if (touches.count(kPointerTouch) > 0) {
    touchMotion(kPointerTouch, cursor->x, cursor->y, time);
  }
  double sx = 0;
  double sy = 0;
  wlr_scene_node* found = wlr_scene_node_at(&scene->tree.node, cursor->x, cursor->y, &sx, &sy);
  wlr_scene_surface* shown =
      found && found->type == WLR_SCENE_NODE_BUFFER
          ? wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(found))
          : nullptr;
  if (shown && !locked) {
    wlr_seat_pointer_notify_enter(seat, shown->surface, sx, sy);
    wlr_seat_pointer_notify_motion(seat, time, sx, sy);
  } else {
    wlr_seat_pointer_notify_clear_focus(seat);
  }
}

// Text input.

void Compositor::Impl::addTextInput(wlr_text_input_v3* handle) {
  auto owned = std::make_unique<TextInput>();
  TextInput* input = owned.get();
  input->handle = handle;
  const auto changed = [this](void*) {
    const bool wanted = activeTextInput() != nullptr;
    if (wanted != textWanted) {
      textWanted = wanted;
      delegate.textInputChanged();
    }
  };
  input->enable.connect(handle->events.enable, changed);
  input->commit.connect(handle->events.commit, changed);
  input->disable.connect(handle->events.disable, changed);
  input->destroy.connect(handle->events.destroy, [this, input, changed](void*) {
    const auto keep = changed;
    std::erase_if(inputs, [input](const auto& each) { return each.get() == input; });
    keep(nullptr);
  });
  inputs.push_back(std::move(owned));
  updateTextInputFocus();
}

void Compositor::Impl::updateTextInputFocus() {
  wlr_surface* focus = seat->keyboard_state.focused_surface;
  for (const auto& input : inputs) {
    wlr_text_input_v3* handle = input->handle;
    if (handle->focused_surface && handle->focused_surface != focus) {
      wlr_text_input_v3_send_leave(handle);
    }
    if (focus && !handle->focused_surface &&
        wl_resource_get_client(handle->resource) == wl_resource_get_client(focus->resource)) {
      wlr_text_input_v3_send_enter(handle, focus);
    }
  }
  const bool wanted = activeTextInput() != nullptr;
  if (wanted != textWanted) {
    textWanted = wanted;
    delegate.textInputChanged();
  }
}

wlr_text_input_v3* Compositor::Impl::activeTextInput() const {
  for (const auto& input : inputs) {
    if (input->handle->focused_surface && input->handle->current_enabled) {
      return input->handle;
    }
  }
  return nullptr;
}

void Compositor::Impl::type(const KeyEvent& event) {
  if (locked || !event.pressed || !seat->keyboard_state.focused_surface) {
    return;
  }
  // Text goes through text input, where the application has it.
  wlr_text_input_v3* input = activeTextInput();
  if (input && !event.control && !event.text.empty() &&
      static_cast<unsigned char>(event.text[0]) >= 0x20) {
    wlr_text_input_v3_send_commit_string(input, event.text.c_str());
    wlr_text_input_v3_send_done(input);
    return;
  }
  // Otherwise as the key of the virtual keyboard that produces the symbol. A
  // typed ASCII character is its own symbol.
  const std::uint32_t symbol =
      event.keysym != 0 || event.text.size() != 1
          ? event.keysym
          : static_cast<std::uint32_t>(static_cast<unsigned char>(event.text.front()));
  wlr_keyboard* keyboard = virtualKeyboard->keyboard;
  xkb_keymap* keymap = keyboard->keymap;
  if (!keymap) {
    return;
  }
  xkb_keycode_t code = 0;
  bool shift = false;
  for (xkb_keycode_t each = xkb_keymap_min_keycode(keymap);
       each <= xkb_keymap_max_keycode(keymap) && code == 0; ++each) {
    for (xkb_level_index_t level = 0; level < 2; ++level) {
      const xkb_keysym_t* symbols = nullptr;
      if (xkb_keymap_key_get_syms_by_level(keymap, each, 0, level, &symbols) == 1 &&
          symbols[0] == symbol) {
        code = each;
        shift = level == 1;
        break;
      }
    }
  }
  if (code == 0) {
    return;
  }
  wlr_keyboard_modifiers modifiers{};
  const auto mask = [keymap](const char* name) {
    const xkb_mod_index_t index = xkb_keymap_mod_get_index(keymap, name);
    return index == XKB_MOD_INVALID ? 0U : 1U << index;
  };
  if (shift || event.shift) {
    modifiers.depressed |= mask(XKB_MOD_NAME_SHIFT);
  }
  if (event.control) {
    modifiers.depressed |= mask(XKB_MOD_NAME_CTRL);
  }
  const auto time = static_cast<std::uint32_t>(g_get_monotonic_time() / 1000);
  wlr_seat_set_keyboard(seat, keyboard);
  wlr_seat_keyboard_notify_modifiers(seat, &modifiers);
  wlr_seat_keyboard_notify_key(seat, time, code - 8, WL_KEYBOARD_KEY_STATE_PRESSED);
  wlr_seat_keyboard_notify_key(seat, time, code - 8, WL_KEYBOARD_KEY_STATE_RELEASED);
  modifiers = {};
  wlr_seat_keyboard_notify_modifiers(seat, &modifiers);
}

// The clipboard.

void Compositor::readClipboard(std::function<void(std::string)> done) {
  wlr_data_source* source = impl_->seat->selection_source;
  const char* type = nullptr;
  if (source) {
    auto** types = static_cast<char**>(source->mime_types.data);
    const std::size_t count = source->mime_types.size / sizeof(char*);
    for (std::size_t i = 0; i < count && !type; ++i) {
      if (std::strcmp(types[i], "text/plain;charset=utf-8") == 0 ||
          std::strcmp(types[i], "text/plain") == 0) {
        type = types[i];
      }
    }
  }
  int ends[2] = {-1, -1};
  if (!type || !g_unix_open_pipe(ends, O_CLOEXEC, nullptr)) {
    done({});
    return;
  }
  wlr_data_source_send(source, type, ends[1]);
  struct Read {
    std::string text;
    std::function<void(std::string)> done;
    int fd;
  };
  auto* read = new Read{{}, std::move(done), ends[0]};
  g_unix_set_fd_nonblocking(ends[0], TRUE, nullptr);
  GSource* watch = g_unix_fd_source_new(ends[0], static_cast<GIOCondition>(G_IO_IN | G_IO_HUP));
  g_source_set_callback(watch,
                        reinterpret_cast<GSourceFunc>(reinterpret_cast<void (*)()>(
                            +[](int fd, GIOCondition, gpointer data) -> gboolean {
                              auto* state = static_cast<Read*>(data);
                              char buffer[4096];
                              const ssize_t count = ::read(fd, buffer, sizeof(buffer));
                              if (count > 0 && state->text.size() < kMaxClipboard) {
                                state->text.append(buffer, static_cast<std::size_t>(count));
                                return G_SOURCE_CONTINUE;
                              }
                              if (count < 0 && errno == EAGAIN) {
                                return G_SOURCE_CONTINUE;
                              }
                              state->done(state->text);
                              return G_SOURCE_REMOVE;
                            })),
                        read, [](gpointer data) {
                          auto* state = static_cast<Read*>(data);
                          ::close(state->fd);
                          delete state;
                        });
  g_source_attach(watch, impl_->loop.context());
  g_source_unref(watch);
}

}  // namespace veyrune::graphics
