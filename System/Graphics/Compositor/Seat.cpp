// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Input. The system gestures take their touches before any client sees them: the
// navigation area's, and an edge swipe once it is clearly horizontal, when the
// client's touch is cancelled. In recents the compositor handles the cards.
// Everything else goes to the surface under the finger, and keys to the focused
// one; while locked only the lock screen is there.
#include <glib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>
#include <utility>

#include "Graphics/Compositor/Devices.h"
#include "Graphics/Compositor/OutputState.h"
#include "Graphics/Compositor/Server.h"

namespace veyrune::graphics {

namespace {

// The width of the edges where the back gesture starts.
constexpr int kEdgeWidth = 20;
// A finger that moved less than this tapped, rather than dragged.
constexpr float kTapSlop = 8;
// A longer press is not a tap.
constexpr std::uint32_t kTapTime = 500;  // milliseconds
// A finger that rests this long at an edge holds what is there, as for a drag,
// and no longer goes back.
constexpr std::uint32_t kHoldTime = 400;  // milliseconds
// An upward release of a card faster than this dismisses it.
constexpr float kDismissSpeed = 1000;
// Past this share of its height a dragged card is likely to go, and the cards
// behind it start to close up, by this share of the distance between cards.
constexpr float kCloseUpFrom = 0.5F;
constexpr float kCloseUp = 0.2F;
// A card leaves no faster than this.
constexpr float kFastestFling = 4000;

const wlr_keyboard_impl kSystemKeyboard = {.name = "veyrune-keyboard", .led_update = nullptr};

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

// The clock of input events, as libinput reports it.
std::uint32_t eventTime() { return static_cast<std::uint32_t>(g_get_monotonic_time() / 1000); }

}  // namespace

void Compositor::Impl::initializeSeat() {
  seat = wlr_seat_create(display, "seat0");
  wlr_seat_set_capabilities(
      seat, WL_SEAT_CAPABILITY_TOUCH | WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
  cursor = wlr_cursor_create();
  wlr_cursor_attach_output_layout(cursor, outputLayout);
  cursorImages = wlr_xcursor_manager_create(nullptr, 24);

  systemKeyboard = std::make_unique<KeyboardDevice>();
  wlr_keyboard_init(&systemKeyboard->owned, &kSystemKeyboard, kSystemKeyboard.name);
  systemKeyboard->isVirtual = true;
  systemKeyboard->keyboard = &systemKeyboard->owned;
  setKeymap(systemKeyboard->keyboard);
  wlr_seat_set_keyboard(seat, systemKeyboard->keyboard);

  listeners.newInput.connect(backend->events.new_input, [this](void* data) {
    addInput(static_cast<wlr_input_device*>(data));
  });

  listeners.touchDown.connect(cursor->events.touch_down, [this](void* data) {
    const auto* event = static_cast<wlr_touch_down_event*>(data);
    double x = 0;
    double y = 0;
    wlr_cursor_absolute_to_layout_coords(cursor, &event->touch->base, event->x, event->y, &x, &y);
    wlr_cursor_unset_image(cursor);
    if (delegate_.userInput()) {
      touchDown(event->touch_id, x, y, event->time_msec);
    }
  });
  listeners.touchMotion.connect(cursor->events.touch_motion, [this](void* data) {
    const auto* event = static_cast<wlr_touch_motion_event*>(data);
    double x = 0;
    double y = 0;
    wlr_cursor_absolute_to_layout_coords(cursor, &event->touch->base, event->x, event->y, &x, &y);
    delegate_.userInput();
    touchMotion(event->touch_id, x, y, event->time_msec);
  });
  listeners.touchUp.connect(cursor->events.touch_up, [this](void* data) {
    const auto* event = static_cast<wlr_touch_up_event*>(data);
    touchUp(event->touch_id, event->time_msec, false);
  });
  listeners.touchCancel.connect(cursor->events.touch_cancel, [this](void* data) {
    const auto* event = static_cast<wlr_touch_cancel_event*>(data);
    touchUp(event->touch_id, event->time_msec, true);
  });
  listeners.touchFrame.connect(cursor->events.touch_frame,
                               [this](void*) { wlr_seat_touch_notify_frame(seat); });

  listeners.cursorMotion.connect(cursor->events.motion, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_motion_event*>(data);
    delegate_.userInput();
    wlr_cursor_move(cursor, &event->pointer->base, event->delta_x, event->delta_y);
    pointerMoved(event->time_msec);
  });
  listeners.cursorMotionAbsolute.connect(cursor->events.motion_absolute, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_motion_absolute_event*>(data);
    delegate_.userInput();
    wlr_cursor_warp_absolute(cursor, &event->pointer->base, event->x, event->y);
    pointerMoved(event->time_msec);
  });
  listeners.cursorButton.connect(cursor->events.button, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_button_event*>(data);
    if (!delegate_.userInput()) {
      return;
    }
    const bool pressed = event->state == WL_POINTER_BUTTON_STATE_PRESSED;
    // The first button held acts as the finger; others only reach the client.
    if (pressed && (!pointerButton || pointerButton == event->button)) {
      pointerButton = event->button;
      touchDown(kPointerTouch, cursor->x, cursor->y, event->time_msec);
    }
    const bool drives = pointerButton == event->button;
    const auto found = touches.find(kPointerTouch);
    if (!pressed && drives && drag && drag->touch == kPointerTouch) {
      dragRelease();
    }
    // A release also reaches a client that holds the button after the finger
    // it belonged to has ended.
    const std::span held(seat->pointer_state.buttons, seat->pointer_state.button_count);
    if ((found != touches.end() && found->second.owner == TouchPoint::Owner::Client) ||
        (!pressed && std::ranges::find(held, event->button) != held.end())) {
      wlr_seat_pointer_notify_button(seat, event->time_msec, event->button, event->state);
    }
    if (!pressed && drives) {
      pointerButton.reset();
      touchUp(kPointerTouch, event->time_msec, false);
    }
  });
  listeners.cursorAxis.connect(cursor->events.axis, [this](void* data) {
    const auto* event = static_cast<wlr_pointer_axis_event*>(data);
    delegate_.userInput();
    wlr_seat_pointer_notify_axis(seat, event->time_msec, event->orientation, event->delta,
                                 event->delta_discrete, event->source, event->relative_direction);
  });
  listeners.cursorFrame.connect(cursor->events.frame,
                                [this](void*) { wlr_seat_pointer_notify_frame(seat); });

  listeners.setSelection.connect(seat->events.request_set_selection, [this](void* data) {
    const auto* event = static_cast<wlr_seat_request_set_selection_event*>(data);
    if (clipboard) {
      clipboard->requested(event->source);
    }
    wlr_seat_set_selection(seat, event->source, event->serial);
  });
  listeners.selectionSet.connect(seat->events.set_selection, [this](void*) {
    if (clipboard) {
      clipboard->changed();
    }
  });
}

void Compositor::Impl::addInput(wlr_input_device* device) {
  switch (device->type) {
    case WLR_INPUT_DEVICE_KEYBOARD: {
      auto owned = std::make_unique<KeyboardDevice>();
      KeyboardDevice* keyboard = owned.get();
      keyboard->keyboard = wlr_keyboard_from_input_device(device);
      // The input method's virtual keyboards bring their own keymaps.
      keyboard->isVirtual = wlr_input_device_get_virtual_keyboard(device) != nullptr;
      if (!keyboard->isVirtual) {
        if (!setKeymap(keyboard->keyboard)) {
          return;
        }
        wlr_keyboard_set_repeat_info(keyboard->keyboard, 25, 600);
      }
      keyboard->key.connect(keyboard->keyboard->events.key, [this, keyboard](void* data) {
        keyboardKey(*keyboard, *static_cast<wlr_keyboard_key_event*>(data));
      });
      keyboard->modifiers.connect(keyboard->keyboard->events.modifiers, [this, keyboard](void*) {
        wlr_seat_set_keyboard(seat, keyboard->keyboard);
        wlr_seat_keyboard_notify_modifiers(seat, &keyboard->keyboard->modifiers);
      });
      keyboard->destroy.connect(device->events.destroy, [this, keyboard](void*) {
        std::erase_if(keyboards, [keyboard](const auto& each) { return each.get() == keyboard; });
        wlr_seat_set_keyboard(seat, systemKeyboard->keyboard);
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
  if (!state) {
    return;
  }
  KeyEvent key;
  key.keysym = xkb_state_key_get_one_sym(state, code);
  key.pressed = pressed;
  // Switching virtual terminals stays possible, for recovery.
  if (session && pressed && !keyboard.isVirtual && key.keysym >= XKB_KEY_XF86Switch_VT_1 &&
      key.keysym <= XKB_KEY_XF86Switch_VT_12) {
    wlr_session_change_vt(session, key.keysym - XKB_KEY_XF86Switch_VT_1 + 1);
    return;
  }
  if (!pressed && keyboard.consumed.erase(event.keycode) > 0) {
    delegate_.key(key);
    return;
  }
  if (!keyboard.isVirtual && delegate_.key(key)) {
    if (pressed) {
      keyboard.consumed.insert(event.keycode);
    }
    return;
  }
  if (drag && pressed && key.keysym == XKB_KEY_Escape) {
    cancelDrag();
    keyboard.consumed.insert(event.keycode);
    return;
  }
  // Only the focused surface receives keys: while locked, the lock screen.
  wlr_seat_set_keyboard(seat, keyboard.keyboard);
  wlr_seat_keyboard_notify_key(seat, event.time_msec, event.keycode, event.state);
}

void Compositor::Impl::touchDown(int id, double x, double y, std::uint32_t time) {
  const SkPoint point = {static_cast<float>(x), static_cast<float>(y)};
  TouchPoint touch;
  const SkISize screen = logicalSize();
  const bool gestures = !locked && options.mode == SessionMode::Session;
  // A second finger makes a back gesture something else.
  if (backTouch && *backTouch != id) {
    backGesture.cancel();
    backPanel->release(false);
  }
  if (navigationTouch || drag) {
    // A second finger takes no part while the first one navigates or drags.
    touches[id] = touch;
    return;
  }
  const int navigationArea = navigationHeight();
  if (gestures && navigationArea > 0 &&
      y >= static_cast<double>(screen.height() - navigationArea)) {
    touch.owner = TouchPoint::Owner::Navigation;
    touches[id] = touch;
    navigationTouch = id;
    navigation.begin(point, milliseconds(time), static_cast<float>(screen.width()));
    gesturePose.reset();
    return;
  }
  // Home alone has nowhere to go back to: its pages keep the swipes from the edge.
  const bool behind = front != Front::Home || options.mode == SessionMode::Setup || takesBack ||
                      modalOverlay() || splashShown() || (inputMethod && inputMethod->shown());
  // A finger's gesture: a mouse has keys for it, and no cancel for what it
  // pressed.
  if (!locked && options.mode != SessionMode::Greeter && behind && !backTouch &&
      id != kPointerTouch &&
      (x < kEdgeWidth || x >= static_cast<double>(screen.width() - kEdgeWidth))) {
    backTouch = id;
    backGesture.begin(point, x < kEdgeWidth);
  }

  double sx = 0;
  double sy = 0;
  wlr_scene_node* found = wlr_scene_node_at(&scene->tree.node, x, y, &sx, &sy);
  wlr_surface* surface = nullptr;
  if (found && found->type == WLR_SCENE_NODE_BUFFER) {
    if (wlr_scene_surface* shown =
            wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(found))) {
      surface = shown->surface;
    }
  }
  LayerSurface* layer = surface ? layerOf(surface) : nullptr;
  if (front == Front::Recents && !locked &&
      SkRect::Make(recentsArea).contains(point.x(), point.y()) &&
      (!layer || layer->handle->current.layer < ZWLR_LAYER_SHELL_V1_LAYER_TOP)) {
    touch.owner = TouchPoint::Owner::Recents;
    touches[id] = touch;
    recentsDown(id, point, milliseconds(time));
    return;
  }
  if (!surface) {
    touches[id] = touch;
    return;
  }
  // Any other touch ends a walk through the windows.
  commitSwitch();
  touch.owner = TouchPoint::Owner::Client;
  touch.originX = x - sx;
  touch.originY = y - sy;
  touch.start = point;
  touch.last = point;
  touch.startTime = time;
  touch.client = wl_resource_get_client(surface->resource);
  touch.surface = surface;
  touches[id] = touch;
  if (layer) {
    focusedLayer = layer->handle->current.keyboard_interactive ==
                           ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE
                       ? focusedLayer
                       : layer;
  } else {
    focusedLayer = nullptr;
  }
  updateFocus();
  if (id == kPointerTouch) {
    wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
  } else {
    wlr_seat_touch_notify_down(seat, surface, time, id, sx, sy);
  }
}

void Compositor::Impl::touchMotion(int id, double x, double y, std::uint32_t time) {
  const auto found = touches.find(id);
  if (found == touches.end()) {
    return;
  }
  TouchPoint& touch = found->second;
  const SkPoint point = {static_cast<float>(x), static_cast<float>(y)};
  touch.last = point;
  if (drag && drag->touch == id) {
    dragMotion(x, y, time);
    return;
  }
  if (backTouch == id && backGesture.state() == BackGesture::State::Pending && !touch.moved &&
      touch.owner == TouchPoint::Owner::Client && time - touch.startTime >= kHoldTime) {
    backTouch.reset();
  }
  if (backTouch == id && backGesture.state() != BackGesture::State::Rejected) {
    if (backGesture.move(point) == BackGesture::State::Claimed) {
      if (touch.owner != TouchPoint::Owner::Ignored) {
        // What the finger was doing ends, so that it does nothing more.
        if (touch.owner == TouchPoint::Owner::Client) {
          cancelClientTouch(id);
        } else if (touch.owner == TouchPoint::Owner::Recents && recentsTouch &&
                   recentsTouch->id == id) {
          recentsUp(point, milliseconds(time), true);
        }
        touch.owner = TouchPoint::Owner::Ignored;
      }
      if (!backPanel->active()) {
        backPanel->begin(backGesture.fromLeft(), backGesture.startY(), logicalSize());
      }
      backPanel->pull(backGesture.travel(), point.y(), backGesture.armed());
      return;
    }
  }
  switch (touch.owner) {
    case TouchPoint::Owner::Navigation:
      navigation.move(point, milliseconds(time));
      followNavigation();
      scheduleHold();
      break;
    case TouchPoint::Owner::Recents:
      recentsMotion(point, milliseconds(time));
      break;
    case TouchPoint::Owner::Client:
      if (SkPoint::Distance(point, touch.start) > kTapSlop) {
        touch.moved = true;
      }
      if (id != kPointerTouch) {
        wlr_seat_touch_notify_motion(seat, time, id, x - touch.originX, y - touch.originY);
      }
      break;
    case TouchPoint::Owner::Ignored:
      break;
  }
}

void Compositor::Impl::touchUp(int id, std::uint32_t time, bool cancelled) {
  if (drag && drag->touch == id && id != kPointerTouch) {
    // Before the finger leaves the seat, which would drop it where it was.
    if (cancelled) {
      cancelDrag();
    } else {
      dragRelease();
    }
  }
  const auto found = touches.find(id);
  if (found == touches.end()) {
    return;
  }
  const TouchPoint touch = found->second;
  touches.erase(found);
  if (backTouch == id) {
    const bool go = !cancelled && backGesture.armed();
    backTouch.reset();
    backPanel->release(go);
    if (go) {
      back();
    }
  }
  switch (touch.owner) {
    case TouchPoint::Owner::Navigation: {
      navigationTouch.reset();
      const auto outcome = cancelled ? NavigationGesture::Outcome::Stay
                                     : navigation.release(navigation.last(), milliseconds(time));
      finishNavigation(outcome);
      // A tap in the navigation area over the keyboard is the keyboard's, for
      // its chevron.
      if (!cancelled && navigation.direction() == NavigationGesture::Direction::Undecided) {
        forwardTap(id, navigation.last(), time);
      }
      break;
    }
    case TouchPoint::Owner::Recents:
      if (recentsTouch) {
        recentsUp(recentsTouch->last, milliseconds(time), cancelled);
      }
      break;
    case TouchPoint::Owner::Client:
      if (inputMethod && !cancelled && !touch.moved && time - touch.startTime < kTapTime) {
        inputMethod->tapped(touch.client, touch.surface,
                            static_cast<double>(touch.start.y()) - touch.originY);
      }
      if (id == kPointerTouch) {
        break;
      }
      if (cancelled) {
        // Only this touch is left to cancel; the others of its client were
        // cancelled with it.
        if (const wlr_touch_point* point = wlr_seat_touch_get_point(seat, id)) {
          wlr_seat_touch_notify_cancel(seat, point->client);
        }
      } else {
        wlr_seat_touch_notify_up(seat, time, id);
      }
      break;
    case TouchPoint::Owner::Ignored:
      break;
  }
}

// A cancel covers every touch of the client. A lift instead would make a pressed
// control act.
void Compositor::Impl::cancelClientTouch(int id) {
  const wlr_touch_point* touch = wlr_seat_touch_get_point(seat, id);
  if (!touch) {
    return;
  }
  wlr_seat_client* client = touch->client;
  for (auto& [other, point] : touches) {
    const wlr_touch_point* each =
        point.owner == TouchPoint::Owner::Client ? wlr_seat_touch_get_point(seat, other) : nullptr;
    if (each && each->client == client) {
      point.owner = TouchPoint::Owner::Ignored;
    }
  }
  wlr_seat_touch_notify_cancel(seat, client);
}

void Compositor::Impl::cancelTouches() {
  cancelDrag();
  std::vector<int> ids;
  for (const auto& [id, point] : touches) {
    ids.push_back(id);
  }
  for (const int id : ids) {
    touchUp(id, eventTime(), true);
  }
}

void Compositor::Impl::forwardTap(int id, SkPoint point, std::uint32_t time) {
  double x = 0;
  double y = 0;
  wlr_scene_node* found = wlr_scene_node_at(&keyboardTree->node, static_cast<double>(point.x()),
                                            static_cast<double>(point.y()), &x, &y);
  wlr_scene_surface* shown =
      found && found->type == WLR_SCENE_NODE_BUFFER
          ? wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(found))
          : nullptr;
  if (!shown || id == kPointerTouch) {
    return;
  }
  wlr_seat_touch_notify_down(seat, shown->surface, time, id, x, y);
  wlr_seat_touch_notify_up(seat, time, id);
  wlr_seat_touch_notify_frame(seat);
}

void Compositor::Impl::scheduleHold() {
  holdTimer.reset();
  const auto deadline = navigation.deadline();
  if (!deadline) {
    return;
  }
  const auto wait = std::max(*deadline - milliseconds(eventTime()), std::chrono::milliseconds(0));
  holdTimer = loop.after(wait, [this] {
    holdTimer.reset();
    if (!navigationTouch) {
      return;
    }
    if (navigation.advance(milliseconds(eventTime()))) {
      followNavigation();
    }
    scheduleHold();
  });
}

void Compositor::Impl::recentsDown(int id, SkPoint point, std::chrono::milliseconds time) {
  RecentsTouch touch;
  touch.id = id;
  touch.start = point;
  touch.last = point;
  touch.scrollStart = recentsScroll;
  const std::vector<Toplevel*> windows = cardWindows();
  for (std::size_t i = 0; i < windows.size(); ++i) {
    if (cardPose(static_cast<int>(i)).rect.contains(point.x(), point.y())) {
      touch.card = windows[i]->id;
    }
  }
  touch.velocity.add(time, point);
  recentsTouch = std::move(touch);
}

void Compositor::Impl::recentsMotion(SkPoint point, std::chrono::milliseconds time) {
  if (!recentsTouch) {
    return;
  }
  RecentsTouch& touch = *recentsTouch;
  touch.velocity.add(time, point);
  touch.last = point;
  const float dx = point.x() - touch.start.x();
  const float dy = point.y() - touch.start.y();
  if (touch.axis == RecentsTouch::Axis::Undecided) {
    if (std::hypot(dx, dy) <= kTapSlop) {
      return;
    }
    touch.axis = touch.card != 0 && dy < 0 && std::abs(dy) > std::abs(dx)
                     ? RecentsTouch::Axis::Vertical
                     : RecentsTouch::Axis::Horizontal;
  }
  const std::vector<Toplevel*> windows = cardWindows();
  if (touch.axis == RecentsTouch::Axis::Horizontal) {
    const RecentsLayout layout = recentsLayout();
    const float margin = layout.pitch() * 0.3F;
    recentsScroll = std::clamp(touch.scrollStart + dx, -margin,
                               layout.largestScroll(static_cast<int>(windows.size())) + margin);
    for (std::size_t i = 0; i < windows.size(); ++i) {
      stage->set(windows[i]->id, windows[i]->appId(), cardPose(static_cast<int>(i)));
    }
    return;
  }
  const auto dragged = std::find_if(windows.begin(), windows.end(),
                                    [&touch](const auto* each) { return each->id == touch.card; });
  if (dragged == windows.end()) {
    return;
  }
  const auto index = static_cast<int>(dragged - windows.begin());
  Pose pose = cardPose(index);
  const float up = std::min(dy, 0.0F);
  const float away = std::min(-up / std::max(pose.rect.height(), 1.0F), 1.0F);
  pose.alpha = 1 - away * 0.6F;
  pose.rect.offset(0, up);
  stage->set(touch.card, (*dragged)->appId(), pose);
  stage->raise(touch.card);
  // The older cards, which take its place once it has gone, begin to close up
  // as that becomes likely.
  const RecentsLayout layout = recentsLayout();
  const float likely = std::clamp((away - kCloseUpFrom) / (1 - kCloseUpFrom), 0.0F, 1.0F);
  // Until then they are left to their own motion, and after, follow it back.
  touch.closingUp = touch.closingUp || likely > 0;
  for (std::size_t i = static_cast<std::size_t>(index) + 1; touch.closingUp && i < windows.size();
       ++i) {
    Pose neighbour = cardPose(static_cast<int>(i));
    neighbour.rect.offset(likely * layout.pitch() * kCloseUp, 0);
    stage->set(windows[i]->id, windows[i]->appId(), neighbour);
  }
}

void Compositor::Impl::recentsUp(SkPoint point, std::chrono::milliseconds time, bool cancelled) {
  if (!recentsTouch) {
    return;
  }
  RecentsTouch touch = std::move(*recentsTouch);
  recentsTouch.reset();
  const foundation::Curve settle = foundation::Curve::spring(0.3F, 1.0F);
  if (cancelled) {
    recentsScroll = touch.scrollStart;
    layoutRecents(settle);
    return;
  }
  touch.velocity.add(time, point);
  const std::vector<Toplevel*> windows = cardWindows();
  const int count = static_cast<int>(windows.size());
  switch (touch.axis) {
    case RecentsTouch::Axis::Undecided:
      if (Toplevel* card = find(touch.card)) {
        activate(*card, true);
      } else {
        goHome(true);
      }
      return;
    case RecentsTouch::Axis::Horizontal: {
      const RecentsLayout layout = recentsLayout();
      recentsScroll =
          layout.scrollTo(layout.settle(recentsScroll, touch.velocity.velocity().x(), count));
      layoutRecents(settle);
      return;
    }
    case RecentsTouch::Axis::Vertical:
      break;
  }
  Toplevel* card = find(touch.card);
  const RecentsLayout layout = recentsLayout();
  const float dy = point.y() - touch.start.y();
  const float speed = touch.velocity.velocity().y();
  // Dragged far up and not flung back down, or flung up.
  if (card && card->mapped &&
      ((dy < -layout.card().height() / 2 && speed < kDismissSpeed) || speed < -kDismissSpeed)) {
    Pose gone = stage->pose(card->id).value_or(fullPose());
    gone.rect.offset(0, -gone.rect.bottom());
    gone.alpha = 0;
    stage->animate(card->id, gone, settle, {}, SkPoint{0, std::max(speed, -kFastestFling)});
    requestClose(*card);
    recentsScroll = std::min(recentsScroll, layout.largestScroll(count - 1));
  }
  layoutRecents(settle);
}

wlr_xdg_popup* Compositor::Impl::popupOfActive() const {
  const Toplevel* current = find(active);
  if (!current) {
    return nullptr;
  }
  // The newest popup whose chain of parents ends at the window in front.
  for (auto it = popups.rbegin(); it != popups.rend(); ++it) {
    wlr_surface* parent = (*it)->handle->parent;
    while (parent) {
      const wlr_xdg_surface* shell = wlr_xdg_surface_try_from_wlr_surface(parent);
      if (!shell || shell->role != WLR_XDG_SURFACE_ROLE_POPUP || !shell->popup) {
        break;
      }
      parent = shell->popup->parent;
    }
    if (parent == current->surface()) {
      return (*it)->handle;
    }
  }
  return nullptr;
}

void Compositor::Impl::dismissPopups() {
  // Newest first, so that a submenu goes before its menu; each leaves the list.
  while (wlr_xdg_popup* popup = popupOfActive()) {
    wlr_xdg_popup_destroy(popup);
  }
}

bool Compositor::Impl::modalOverlay() const {
  return std::any_of(layerSurfaces.begin(), layerSurfaces.end(), [](const auto& layer) {
    return layer->handle->surface->mapped &&
           layer->handle->current.keyboard_interactive ==
               ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE;
  });
}

void Compositor::Impl::back() {
  if (locked) {
    channel->sendBack();
    return;
  }
  // As on Android: first the keyboard, then whatever is over the window.
  if (inputMethod && inputMethod->dismiss()) {
    return;
  }
  if (modalOverlay() || takesBack) {
    channel->sendBack();
    return;
  }
  switch (front) {
    case Front::Recents:
      goHome(true);
      return;
    case Front::Home:
      // Back from an application that has not yet shown is back to home.
      if (splashShown()) {
        goHome(true);
      } else {
        channel->sendBack();
      }
      return;
    case Front::Application:
      break;
  }
  if (wlr_xdg_popup* popup = popupOfActive()) {
    wlr_xdg_popup_destroy(popup);
    return;
  }
  // The key that applications with a way back understand; others ignore it.
  wlr_seat_set_keyboard(seat, systemKeyboard->keyboard);
  const std::uint32_t time = eventTime();
  wlr_seat_keyboard_notify_key(seat, time, KEY_BACK, WL_KEYBOARD_KEY_STATE_PRESSED);
  wlr_seat_keyboard_notify_key(seat, time, KEY_BACK, WL_KEYBOARD_KEY_STATE_RELEASED);
}

void Compositor::Impl::pointerMoved(std::uint32_t time) {
  wlr_cursor_set_xcursor(cursor, cursorImages, "default");
  if (touches.contains(kPointerTouch)) {
    touchMotion(kPointerTouch, cursor->x, cursor->y, time);
  }
  double sx = 0;
  double sy = 0;
  wlr_scene_node* found = wlr_scene_node_at(&scene->tree.node, cursor->x, cursor->y, &sx, &sy);
  wlr_scene_surface* shown =
      found && found->type == WLR_SCENE_NODE_BUFFER
          ? wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(found))
          : nullptr;
  if (shown) {
    wlr_seat_pointer_notify_enter(seat, shown->surface, sx, sy);
    wlr_seat_pointer_notify_motion(seat, time, sx, sy);
  } else {
    wlr_seat_pointer_notify_clear_focus(seat);
  }
}

}  // namespace veyrune::graphics
